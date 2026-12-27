#include "database.h"
#include "path_utils.h"
#include <sqlite3.h>
#include <set>
#include <string>
#include <fstream>
namespace msf {
static sqlite3* D(void* p){return reinterpret_cast<sqlite3*>(p);}
static sqlite3_stmt* S(void* p){return reinterpret_cast<sqlite3_stmt*>(p);}

static std::string pairKey(const std::string& a,const std::string& b){return a<=b?a+"\x1f"+b:b+"\x1f"+a;}
static std::string thumbQuickHash(const std::string& path){std::ifstream f(path_from_utf8(path),std::ios::binary);if(!f)return{};unsigned char b[65536];f.read(reinterpret_cast<char*>(b),sizeof(b));const std::size_t n=static_cast<std::size_t>(f.gcount());std::uint64_t h=1469598103934665603ULL;for(std::size_t i=0;i<n;++i){h^=b[i];h*=1099511628211ULL;}return std::to_string(h);}

Database::~Database(){ close(); }

// Windows cannot delete a file that is still open (unlike POSIX), so callers
// must close the database before removing its files.
void Database::close(){
    finalizeStatements();
    if(db_){ sqlite3_close(D(db_)); db_=nullptr; }
    txActive_=false; // 0.9.4.151: a closed handle holds no transaction
}

bool Database::open(const std::string& p){
    close();
    path_=p;
    const int rc=sqlite3_open(path_.c_str(),reinterpret_cast<sqlite3**>(&db_));
    if(rc!=SQLITE_OK){ if(db_){sqlite3_close(D(db_));db_=nullptr;} return false; }
    // Keep database operations responsive when the resident monitor and a foreground scan overlap.
    sqlite3_busy_timeout(D(db_),5000);
    return true;
}

bool Database::exec(const char* sql) const {
    char* e=nullptr;
    const int rc=sqlite3_exec(D(db_),sql,nullptr,nullptr,&e);
    sqlite3_free(e);
    return rc==SQLITE_OK;
}

void Database::finalizeStatements(){
    if(upsertStmt_) sqlite3_finalize(S(upsertStmt_));
    if(removeStmt_) sqlite3_finalize(S(removeStmt_));
    if(containsStmt_) sqlite3_finalize(S(containsStmt_));
    upsertStmt_=removeStmt_=containsStmt_=nullptr;
}

bool Database::prepareStatements(){
    finalizeStatements();
    const char* upsert=
      "INSERT INTO files(path,size,modified,quick_hash,fingerprint,kind,duration,mirror_fingerprint,"
      "crop_4x3,crop_1x1,crop_9x16,mirror_crop_4x3,mirror_crop_1x1,mirror_crop_9x16,analysis_failed) "
      "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(path) DO UPDATE SET "
      "size=excluded.size,modified=excluded.modified,quick_hash=excluded.quick_hash,"
      "fingerprint=excluded.fingerprint,kind=excluded.kind,duration=excluded.duration,"
      "mirror_fingerprint=excluded.mirror_fingerprint,crop_4x3=excluded.crop_4x3,"
      "crop_1x1=excluded.crop_1x1,crop_9x16=excluded.crop_9x16,"
      "mirror_crop_4x3=excluded.mirror_crop_4x3,mirror_crop_1x1=excluded.mirror_crop_1x1,"
      "mirror_crop_9x16=excluded.mirror_crop_9x16,"
      "analysis_failed=excluded.analysis_failed";
    const char* remove="DELETE FROM files WHERE path=?";
    const char* contains="SELECT 1 FROM files WHERE path=? AND size=? AND modified=? AND quick_hash=? LIMIT 1";
    sqlite3_stmt* a=nullptr;
    if(sqlite3_prepare_v2(D(db_),upsert,-1,&a,nullptr)!=SQLITE_OK) return false; upsertStmt_=a;
    if(sqlite3_prepare_v2(D(db_),remove,-1,&a,nullptr)!=SQLITE_OK){finalizeStatements();return false;} removeStmt_=a;
    if(sqlite3_prepare_v2(D(db_),contains,-1,&a,nullptr)!=SQLITE_OK){finalizeStatements();return false;} containsStmt_=a;
    return true;
}

bool Database::initialize(){
 if(!db_) return false;
 // WAL + NORMAL is appropriate for a local index: readers remain responsive while a scan/monitor writes.
 if(!exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA busy_timeout=5000; PRAGMA temp_store=MEMORY;")) return false;
 if(!exec("CREATE TABLE IF NOT EXISTS files(path TEXT PRIMARY KEY,size INTEGER NOT NULL,modified INTEGER NOT NULL,quick_hash TEXT NOT NULL,fingerprint INTEGER NOT NULL DEFAULT 0,kind INTEGER NOT NULL DEFAULT 0,duration REAL NOT NULL DEFAULT 0,mirror_fingerprint INTEGER NOT NULL DEFAULT 0,crop_4x3 INTEGER NOT NULL DEFAULT 0,crop_1x1 INTEGER NOT NULL DEFAULT 0,crop_9x16 INTEGER NOT NULL DEFAULT 0,mirror_crop_4x3 INTEGER NOT NULL DEFAULT 0,mirror_crop_1x1 INTEGER NOT NULL DEFAULT 0,mirror_crop_9x16 INTEGER NOT NULL DEFAULT 0); CREATE INDEX IF NOT EXISTS idx_files_modified ON files(modified);")) return false;
  if(!exec("CREATE TABLE IF NOT EXISTS matches(left_path TEXT NOT NULL,right_path TEXT NOT NULL,percent REAL NOT NULL,PRIMARY KEY(left_path,right_path)); CREATE INDEX IF NOT EXISTS idx_matches_left ON matches(left_path); CREATE INDEX IF NOT EXISTS idx_matches_right ON matches(right_path);")) return false;
   if(!exec("CREATE TABLE IF NOT EXISTS thumbs(path TEXT PRIMARY KEY,modified INTEGER NOT NULL,size INTEGER NOT NULL,quick_hash TEXT NOT NULL DEFAULT '',jpeg BLOB NOT NULL);")) return false;
   bool hasThumbQuick=false; sqlite3_stmt* thumbInfo=nullptr;
   if(sqlite3_prepare_v2(D(db_),"PRAGMA table_info(thumbs)",-1,&thumbInfo,nullptr)==SQLITE_OK){while(sqlite3_step(thumbInfo)==SQLITE_ROW){const auto* n=sqlite3_column_text(thumbInfo,1);if(n&&std::string(reinterpret_cast<const char*>(n))=="quick_hash"){hasThumbQuick=true;break;}}sqlite3_finalize(thumbInfo);}
   if(!hasThumbQuick&&!exec("ALTER TABLE thumbs ADD COLUMN quick_hash TEXT NOT NULL DEFAULT '';")) return false;
  if(!exec("CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY,value TEXT NOT NULL);")) return false;
   if(!exec("CREATE TABLE IF NOT EXISTS thumbs(path TEXT PRIMARY KEY,modified INTEGER NOT NULL,size INTEGER NOT NULL,jpeg BLOB NOT NULL);")) return false;
  // 1.0.5 scan-trace table (additive; old readers ignore it). One row per
  // admitted file per scan: admission/start/finish timestamps plus outcome.
  // finished_ms==0 means the outcome was never observed (interrupted).
  if(!exec("CREATE TABLE IF NOT EXISTS file_trace(path TEXT PRIMARY KEY,admitted_ms INTEGER NOT NULL DEFAULT 0,started_ms INTEGER NOT NULL DEFAULT 0,finished_ms INTEGER NOT NULL DEFAULT 0,outcome TEXT NOT NULL DEFAULT '');")) return false;
  // 1.0.6 content-hash cache (additive; old readers ignore it). One row per
  // in-scope file: its full-content SHA-256 plus the (size,modified) it was
  // computed for, so the dataset fingerprint can skip re-reading unchanged files.
  if(!exec("CREATE TABLE IF NOT EXISTS content_hash(rel TEXT PRIMARY KEY,size INTEGER NOT NULL,modified INTEGER NOT NULL,sha256 TEXT NOT NULL);")) return false;
 // Migrate databases created before mirror-aware fingerprints.
 bool hasMirror=false; sqlite3_stmt* info=nullptr;
 if(sqlite3_prepare_v2(D(db_),"PRAGMA table_info(files)",-1,&info,nullptr)==SQLITE_OK){
   while(sqlite3_step(info)==SQLITE_ROW){ const auto* n=sqlite3_column_text(info,1); if(n && std::string(reinterpret_cast<const char*>(n))=="mirror_fingerprint"){hasMirror=true;break;} }
 }
 sqlite3_finalize(info);
 if(!hasMirror && !exec("ALTER TABLE files ADD COLUMN mirror_fingerprint INTEGER NOT NULL DEFAULT 0;")) return false;
  const char* cols[]={"crop_4x3","crop_1x1","crop_9x16","mirror_crop_4x3","mirror_crop_1x1","mirror_crop_9x16","analysis_failed"};
 // One PRAGMA pass is enough for all legacy crop columns.
  bool present[7]={false,false,false,false,false,false,false};
  if(sqlite3_prepare_v2(D(db_),"PRAGMA table_info(files)",-1,&info,nullptr)==SQLITE_OK){
    while(sqlite3_step(info)==SQLITE_ROW){
      const auto* n=sqlite3_column_text(info,1); if(!n) continue;
      const std::string name(reinterpret_cast<const char*>(n));
      for(int i=0;i<7;++i) if(name==cols[i]) present[i]=true;
    }
  }
  sqlite3_finalize(info);
   for(int i=0;i<7;++i) if(!present[i]){
     const std::string q="ALTER TABLE files ADD COLUMN "+std::string(cols[i])+" INTEGER NOT NULL DEFAULT 0;";
     if(!exec(q.c_str())) return false;
   }
  if(!prepareStatements()) return false;
  // Migrations above are idempotent, so after a successful open the schema is
  // always current: stamp it (diagnostics + future breaking-change gates).
  setDbVersion(kDatabaseVersion);
  return true;
}

bool Database::beginTransaction(){ if(!db_ || !exec("BEGIN IMMEDIATE TRANSACTION;")) return false; txActive_=true; return true; }
bool Database::commitTransaction(){ if(!db_ || !exec("COMMIT;")) return false; txActive_=false; return true; }
bool Database::rollbackTransaction(){ if(!db_ || !exec("ROLLBACK;")) return false; txActive_=false; return true; }

bool Database::upsert(const FileState& x){
 if(!db_) return false;
 if(!upsertStmt_ && !prepareStatements()) return false;
 sqlite3_stmt* s=S(upsertStmt_);
 sqlite3_reset(s); sqlite3_clear_bindings(s);
 sqlite3_bind_text(s,1,x.path.c_str(),-1,SQLITE_TRANSIENT);
 sqlite3_bind_int64(s,2,(sqlite3_int64)x.size); sqlite3_bind_int64(s,3,(sqlite3_int64)x.modified);
 sqlite3_bind_text(s,4,x.quickHash.c_str(),-1,SQLITE_TRANSIENT); sqlite3_bind_int64(s,5,(sqlite3_int64)x.fingerprint);
 sqlite3_bind_int(s,6,x.kind); sqlite3_bind_double(s,7,x.duration); sqlite3_bind_int64(s,8,(sqlite3_int64)x.mirrorFingerprint);
 sqlite3_bind_int64(s,9,(sqlite3_int64)x.crop4x3); sqlite3_bind_int64(s,10,(sqlite3_int64)x.crop1x1); sqlite3_bind_int64(s,11,(sqlite3_int64)x.crop9x16);
 sqlite3_bind_int64(s,12,(sqlite3_int64)x.mirrorCrop4x3); sqlite3_bind_int64(s,13,(sqlite3_int64)x.mirrorCrop1x1); sqlite3_bind_int64(s,14,(sqlite3_int64)x.mirrorCrop9x16);
 sqlite3_bind_int(s,15,x.analysisFailed?1:0);
 return sqlite3_step(s)==SQLITE_DONE;
}

bool Database::remove(const std::string& p){
 if(!db_) return false; if(!removeStmt_ && !prepareStatements()) return false;
 sqlite3_stmt* s=S(removeStmt_); sqlite3_reset(s); sqlite3_clear_bindings(s); sqlite3_bind_text(s,1,p.c_str(),-1,SQLITE_TRANSIENT);
 return sqlite3_step(s)==SQLITE_DONE;
}

// 0.9.4.105 (F): immediate index reflection for user delete/move. One
// transaction so a failure cannot leave a half-forgotten path (file row gone
// but its matches alive, or the reverse).
// 0.9.4.116: the row deletes are shared with forgetNoTransaction() so the
// scan's outer transaction can reuse them (see the header).
bool Database::forgetRows(const std::vector<std::string>& paths){
 if(!db_||paths.empty()) return paths.empty();
 if(!removeStmt_ && !prepareStatements()) return false;
 sqlite3_stmt* rm=S(removeStmt_);
 sqlite3_stmt* m=nullptr; sqlite3_stmt* t=nullptr;
 if(sqlite3_prepare_v2(D(db_),"DELETE FROM matches WHERE left_path=? OR right_path=?",-1,&m,nullptr)!=SQLITE_OK) return false;
 if(sqlite3_prepare_v2(D(db_),"DELETE FROM thumbs WHERE path=?",-1,&t,nullptr)!=SQLITE_OK){sqlite3_finalize(m);return false;}
 bool ok=true;
 for(std::size_t i=0;ok&&i<paths.size();++i){
   const std::string& p=paths[i];
   sqlite3_reset(rm); sqlite3_clear_bindings(rm); sqlite3_bind_text(rm,1,p.c_str(),-1,SQLITE_TRANSIENT);
   ok=sqlite3_step(rm)==SQLITE_DONE;
   if(ok){
     sqlite3_reset(m); sqlite3_clear_bindings(m);
     sqlite3_bind_text(m,1,p.c_str(),-1,SQLITE_TRANSIENT);
     sqlite3_bind_text(m,2,p.c_str(),-1,SQLITE_TRANSIENT);
     ok=sqlite3_step(m)==SQLITE_DONE;
   }
   if(ok){
     sqlite3_reset(t); sqlite3_clear_bindings(t); sqlite3_bind_text(t,1,p.c_str(),-1,SQLITE_TRANSIENT);
     ok=sqlite3_step(t)==SQLITE_DONE;
   }
 }
 sqlite3_finalize(m); sqlite3_finalize(t);
 return ok;
}

bool Database::forget(const std::vector<std::string>& paths){
 if(!db_||paths.empty()) return paths.empty();
 if(!exec("BEGIN IMMEDIATE TRANSACTION;")) return false;
 if(!forgetRows(paths)){ exec("ROLLBACK;"); return false; }
 return exec("COMMIT;");
}

bool Database::forgetNoTransaction(const std::vector<std::string>& paths){
 return forgetRows(paths);
}

bool Database::containsUnchanged(const FileState& x) const{
 if(!db_) return false;
 auto* self=const_cast<Database*>(this); if(!self->containsStmt_ && !self->prepareStatements()) return false;
 sqlite3_stmt* s=S(self->containsStmt_); sqlite3_reset(s); sqlite3_clear_bindings(s);
  sqlite3_bind_text(s,1,x.path.c_str(),-1,SQLITE_TRANSIENT); sqlite3_bind_int64(s,2,(sqlite3_int64)x.size); sqlite3_bind_int64(s,3,(sqlite3_int64)x.modified); sqlite3_bind_text(s,4,x.quickHash.c_str(),-1,SQLITE_TRANSIENT);
 return sqlite3_step(s)==SQLITE_ROW;
}

std::vector<FileState> Database::all() const{
 std::vector<FileState> out; if(!db_) return out;
 sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT path,size,modified,quick_hash,fingerprint,kind,duration,mirror_fingerprint,crop_4x3,crop_1x1,crop_9x16,mirror_crop_4x3,mirror_crop_1x1,mirror_crop_9x16,analysis_failed FROM files ORDER BY path",-1,&s,nullptr)!=SQLITE_OK) return out;
 while(sqlite3_step(s)==SQLITE_ROW){
   FileState x; x.path=(const char*)sqlite3_column_text(s,0); x.size=(std::uint64_t)sqlite3_column_int64(s,1); x.modified=(std::int64_t)sqlite3_column_int64(s,2);
   x.quickHash=(const char*)sqlite3_column_text(s,3); x.fingerprint=(std::uint64_t)sqlite3_column_int64(s,4); x.kind=sqlite3_column_int(s,5); x.duration=sqlite3_column_double(s,6);
   x.mirrorFingerprint=(std::uint64_t)sqlite3_column_int64(s,7); x.crop4x3=(std::uint64_t)sqlite3_column_int64(s,8); x.crop1x1=(std::uint64_t)sqlite3_column_int64(s,9); x.crop9x16=(std::uint64_t)sqlite3_column_int64(s,10);
    x.mirrorCrop4x3=(std::uint64_t)sqlite3_column_int64(s,11); x.mirrorCrop1x1=(std::uint64_t)sqlite3_column_int64(s,12); x.mirrorCrop9x16=(std::uint64_t)sqlite3_column_int64(s,13);
    x.analysisFailed=sqlite3_column_int(s,14)!=0;
   out.push_back(std::move(x));
 }
 sqlite3_finalize(s); return out;
}

// 0.9.4.134: shared implementation. saveMatches() owns its transaction (normal
// callers); saveMatchesNoTransaction() runs inside the caller's transaction
// (forced duplicate re-verification updates rows and pairs atomically so a
// cancel rolls both back). SQLite has no nested BEGIN, hence the split.
bool Database::saveMatchesCore(const std::vector<StoredMatch>& matches){
  if(!db_) return false;
  const char* upsert="INSERT INTO matches(left_path,right_path,percent) VALUES(?,?,?) ON CONFLICT(left_path,right_path) DO UPDATE SET percent=excluded.percent";
  const char* allKey="SELECT left_path,right_path FROM matches";
  sqlite3_stmt* u=nullptr; sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),upsert,-1,&u,nullptr)!=SQLITE_OK) return false;
  if(sqlite3_prepare_v2(D(db_),allKey,-1,&s,nullptr)!=SQLITE_OK){sqlite3_finalize(u);return false;}
  bool ok=true;
  std::vector<std::string> removeKeys;
  while(sqlite3_step(s)==SQLITE_ROW)
    removeKeys.push_back(std::string(reinterpret_cast<const char*>(sqlite3_column_text(s,0)))+"\x1f"+std::string(reinterpret_cast<const char*>(sqlite3_column_text(s,1))));
  sqlite3_finalize(s); s=nullptr;
  std::set<std::string> keep;
  for(const auto& m:matches){
    // Store the ordered form so a pair is represented by exactly one row and
    // loadMatches returns a canonical (sorted) left/right for late-comers.
    const std::string key=pairKey(m.left,m.right);
    const std::size_t sep=key.find('\x1f');
    sqlite3_reset(u); sqlite3_clear_bindings(u);
    sqlite3_bind_text(u,1,key.substr(0,sep).c_str(),-1,SQLITE_TRANSIENT);
    sqlite3_bind_text(u,2,key.substr(sep+1).c_str(),-1,SQLITE_TRANSIENT);
    sqlite3_bind_double(u,3,m.percent);
    if(sqlite3_step(u)!=SQLITE_DONE){ok=false;break;}
    keep.insert(key);
  }
  sqlite3_finalize(u);
  // Drop rows whose files have been deleted or whose pair no longer matches.
  sqlite3_stmt* d=nullptr;
  if(ok && sqlite3_prepare_v2(D(db_),"DELETE FROM matches WHERE left_path=? AND right_path=?",-1,&d,nullptr)==SQLITE_OK){
    for(const auto& k:removeKeys){
      if(keep.find(k)!=keep.end()) continue;
      const std::size_t sep=k.find('\x1f');
      sqlite3_reset(d); sqlite3_clear_bindings(d);
      sqlite3_bind_text(d,1,k.substr(0,sep).c_str(),-1,SQLITE_TRANSIENT);
      sqlite3_bind_text(d,2,k.substr(sep+1).c_str(),-1,SQLITE_TRANSIENT);
      if(sqlite3_step(d)!=SQLITE_DONE){ok=false;}
    }
    sqlite3_finalize(d);
  }
  return ok;
}

bool Database::saveMatches(const std::vector<StoredMatch>& matches){
  if(!db_) return false;
  // 0.9.4.151: scan checkpoints call this while the scan's own transaction is
  // open on the same handle (nested BEGIN would fail and the persist was
  // silently lost). A savepoint nests correctly and keeps the same all-or-
  // nothing contract for the match set.
  if(txActive_){
    if(!exec("SAVEPOINT msf_save;")) return false;
    if(!saveMatchesCore(matches)){ exec("ROLLBACK TO SAVEPOINT msf_save;"); exec("RELEASE SAVEPOINT msf_save;"); return false; }
    return exec("RELEASE SAVEPOINT msf_save;");
  }
  if(!exec("BEGIN IMMEDIATE TRANSACTION;")) return false;
  if(!saveMatchesCore(matches)){ exec("ROLLBACK;"); return false; }
  return exec("COMMIT;");
}

bool Database::saveMatchesNoTransaction(const std::vector<StoredMatch>& matches){
  if(!db_) return false;
  return saveMatchesCore(matches);
}

std::vector<StoredMatch> Database::loadMatches() const{
  std::vector<StoredMatch> out; if(!db_) return out;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT left_path,right_path,percent FROM matches",-1,&s,nullptr)!=SQLITE_OK) return out;
  while(sqlite3_step(s)==SQLITE_ROW){
    StoredMatch m; m.left=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    m.right=reinterpret_cast<const char*>(sqlite3_column_text(s,1)); m.percent=sqlite3_column_double(s,2);
    out.push_back(std::move(m));
  }
  sqlite3_finalize(s); return out;
}

bool Database::traceAdmit(const std::string& path, std::int64_t admittedMs) {
    if (!db_) return false;
    // Re-admission (rescan) resets the row: a new scan gets a fresh trace.
    sqlite3_stmt* s = nullptr;
    static const char* sql =
        "INSERT INTO file_trace(path,admitted_ms,started_ms,finished_ms,outcome)"
        " VALUES(?,?,0,0,'') ON CONFLICT(path) DO UPDATE SET"
        " admitted_ms=excluded.admitted_ms,started_ms=0,finished_ms=0,outcome=''";
    if (sqlite3_prepare_v2(D(db_), sql, -1, &s, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(s, 1, path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(s, 2, (sqlite3_int64)admittedMs);
    const bool ok = sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    return ok;
}

bool Database::traceStart(const std::string& path, std::int64_t startedMs) {
    if (!db_) return false;
    // Keep the first start: retries must not hide the original stall point.
    sqlite3_stmt* s = nullptr;
    static const char* sql =
        "UPDATE file_trace SET started_ms=? WHERE path=? AND started_ms=0";
    if (sqlite3_prepare_v2(D(db_), sql, -1, &s, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(s, 1, (sqlite3_int64)startedMs);
    sqlite3_bind_text(s, 2, path.c_str(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    return ok;
}

bool Database::traceFinish(const std::string& path, std::int64_t finishedMs,
                           const std::string& outcome) {
    if (!db_) return false;
    sqlite3_stmt* s = nullptr;
    static const char* sql =
        "UPDATE file_trace SET finished_ms=?,outcome=? WHERE path=?";
    if (sqlite3_prepare_v2(D(db_), sql, -1, &s, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(s, 1, (sqlite3_int64)finishedMs);
    sqlite3_bind_text(s, 2, outcome.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 3, path.c_str(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    return ok;
}

static std::vector<FileTrace> traceSelect(sqlite3* db, const char* sql) {
    std::vector<FileTrace> out;
    sqlite3_stmt* s = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &s, nullptr) != SQLITE_OK) return out;
    while (sqlite3_step(s) == SQLITE_ROW) {
        FileTrace t;
        const unsigned char* p0 = sqlite3_column_text(s, 0);
        const unsigned char* p4 = sqlite3_column_text(s, 4);
        t.path = p0 ? reinterpret_cast<const char*>(p0) : std::string();
        t.admittedMs = (std::int64_t)sqlite3_column_int64(s, 1);
        t.startedMs = (std::int64_t)sqlite3_column_int64(s, 2);
        t.finishedMs = (std::int64_t)sqlite3_column_int64(s, 3);
        t.outcome = p4 ? reinterpret_cast<const char*>(p4) : std::string();
        out.push_back(std::move(t));
    }
    sqlite3_finalize(s);
    return out;
}

std::vector<FileTrace> Database::traceUnfinished() const {
    if (!db_) return {};
    return traceSelect(D(db_),
        "SELECT path,admitted_ms,started_ms,finished_ms,outcome FROM file_trace"
        " WHERE finished_ms=0 ORDER BY admitted_ms");
}

std::vector<FileTrace> Database::traceAll() const {
    if (!db_) return {};
    return traceSelect(D(db_),
        "SELECT path,admitted_ms,started_ms,finished_ms,outcome FROM file_trace"
        " ORDER BY admitted_ms");
}

std::int64_t Database::traceAdmitted(const std::string& path) const {
    if (!db_) return -1;
    sqlite3_stmt* s = nullptr;
    static const char* sql = "SELECT admitted_ms FROM file_trace WHERE path=?";
    if (sqlite3_prepare_v2(D(db_), sql, -1, &s, nullptr) != SQLITE_OK) return -1;
    sqlite3_bind_text(s, 1, path.c_str(), -1, SQLITE_TRANSIENT);
    std::int64_t out = -1;
    if (sqlite3_step(s) == SQLITE_ROW) out = (std::int64_t)sqlite3_column_int64(s, 0);
    sqlite3_finalize(s);
    return out;
}

bool Database::putThumb(const std::string& path,std::int64_t modified,std::uint64_t size,const std::vector<unsigned char>& jpeg){
  if(!db_||jpeg.empty()) return false;
  sqlite3_stmt* s=nullptr;
   if(sqlite3_prepare_v2(D(db_),"INSERT INTO thumbs(path,modified,size,quick_hash,jpeg) VALUES(?,?,?,?,?) ON CONFLICT(path) DO UPDATE SET modified=excluded.modified,size=excluded.size,quick_hash=excluded.quick_hash,jpeg=excluded.jpeg",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,path.c_str(),-1,SQLITE_TRANSIENT);
   sqlite3_bind_int64(s,2,(sqlite3_int64)modified); sqlite3_bind_int64(s,3,(sqlite3_int64)size); const auto quick=thumbQuickHash(path); sqlite3_bind_text(s,4,quick.c_str(),-1,SQLITE_TRANSIENT);
   sqlite3_bind_blob(s,5,jpeg.data(),(int)jpeg.size(),SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

bool Database::getThumb(const std::string& path,std::int64_t modified,std::uint64_t size,std::vector<unsigned char>& jpeg) const{
  jpeg.clear(); if(!db_) return false;
  sqlite3_stmt* s=nullptr;
   if(sqlite3_prepare_v2(D(db_),"SELECT modified,size,quick_hash,jpeg FROM thumbs WHERE path=?",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,path.c_str(),-1,SQLITE_TRANSIENT);
  bool ok=false;
  if(sqlite3_step(s)==SQLITE_ROW){
     const auto quick=thumbQuickHash(path); const auto* storedQuick=reinterpret_cast<const char*>(sqlite3_column_text(s,2));
     if((std::int64_t)sqlite3_column_int64(s,0)==modified && (std::uint64_t)sqlite3_column_int64(s,1)==size && storedQuick && quick==storedQuick){
       const void* blob=sqlite3_column_blob(s,3); const int n=sqlite3_column_bytes(s,3);
      if(blob&&n>0){ const unsigned char* b=reinterpret_cast<const unsigned char*>(blob); jpeg.assign(b,b+n); ok=true; }
    }
  }
  sqlite3_finalize(s); return ok;
}

bool Database::pruneThumbs(){
  if(!db_) return false;
  return exec("DELETE FROM thumbs WHERE path NOT IN (SELECT path FROM files);");
}

std::string Database::engineVersion() const{
  if(!db_) return "0.0.0";
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='engine_version'",-1,&s,nullptr)!=SQLITE_OK) return "0.0.0";
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v.empty() ? "0.0.0" : v;
}

bool Database::setEngineVersion(const std::string& v){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('engine_version',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,v.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

std::string Database::matchBaseline() const{
  if(!db_) return "";
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='match_baseline'",-1,&s,nullptr)!=SQLITE_OK) return "";
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v;
}

bool Database::setMatchBaseline(const std::string& v){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('match_baseline',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,v.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}
// 0.9.4.154 (D1 crash marker): set while a scan is in flight, cleared on
// every settled exit (complete/cancel/reported failure). Absent = clean.
// A surviving key means the previous process died mid-scan, so the next
// A/AB run must full-verify regardless of match_baseline.
bool Database::setScanDirty(bool v){
  if(!db_) return false;
  if(!v) return exec("DELETE FROM meta WHERE key='scan_dirty';");
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('scan_dirty','1') ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}
bool Database::scanDirty() const{
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='scan_dirty'",-1,&s,nullptr)!=SQLITE_OK) return false;
  bool dirty=false;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    dirty = t && std::string(t)=="1";
  }
  sqlite3_finalize(s); return dirty;
}

std::string Database::dbVersion() const{
  if(!db_) return "0.0.0";
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='db_version'",-1,&s,nullptr)!=SQLITE_OK) return "0.0.0";
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v.empty() ? "0.0.0" : v;
}

bool Database::setDbVersion(const std::string& v){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('db_version',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,v.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

std::string Database::samplingGeneration() const{
  if(!db_) return "0";
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='sampling_generation'",-1,&s,nullptr)!=SQLITE_OK) return "0";
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v.empty() ? "0" : v;
}

bool Database::setSamplingGeneration(const std::string& v){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('sampling_generation',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,v.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

std::string Database::analyzeFrontier() const{
  if(!db_) return {};
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='analyze_frontier'",-1,&s,nullptr)!=SQLITE_OK) return {};
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v;
}

bool Database::setAnalyzeFrontier(const std::string& v){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('analyze_frontier',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,v.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

std::string Database::datasetFingerprintCache() const{
  if(!db_) return {};
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key='dataset_fp_cache'",-1,&s,nullptr)!=SQLITE_OK) return {};
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v;
}

bool Database::setDatasetFingerprintCache(const std::string& v){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES('dataset_fp_cache',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,v.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

std::string Database::metaValue(const std::string& key) const{
  if(!db_) return {};
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT value FROM meta WHERE key=?",-1,&s,nullptr)!=SQLITE_OK) return {};
  sqlite3_bind_text(s,1,key.c_str(),-1,SQLITE_TRANSIENT);
  std::string v;
  if(sqlite3_step(s)==SQLITE_ROW){
    const char* t=reinterpret_cast<const char*>(sqlite3_column_text(s,0));
    if(t) v=t;
  }
  sqlite3_finalize(s); return v;
}

bool Database::setMetaValue(const std::string& key, const std::string& value){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO meta(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,key.c_str(),-1,SQLITE_TRANSIENT);
  sqlite3_bind_text(s,2,value.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}

bool Database::contentHashGet(const std::string& rel, std::uint64_t size, std::int64_t modified, std::string& sha256) const{
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"SELECT sha256,size,modified FROM content_hash WHERE rel=?",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,rel.c_str(),-1,SQLITE_TRANSIENT);
  bool ok=false;
  if(sqlite3_step(s)==SQLITE_ROW){
    const auto* h=sqlite3_column_text(s,0);
    const long long stSize=sqlite3_column_int64(s,1);
    const long long stMod=sqlite3_column_int64(s,2);
    if(h && (std::uint64_t)stSize==size && (std::int64_t)stMod==modified){ sha256=reinterpret_cast<const char*>(h); ok=true; }
  }
  sqlite3_finalize(s); return ok;
}

bool Database::contentHashPut(const std::string& rel, std::uint64_t size, std::int64_t modified, const std::string& sha256){
  if(!db_) return false;
  sqlite3_stmt* s=nullptr;
  if(sqlite3_prepare_v2(D(db_),"INSERT INTO content_hash(rel,size,modified,sha256) VALUES(?,?,?,?) ON CONFLICT(rel) DO UPDATE SET size=excluded.size,modified=excluded.modified,sha256=excluded.sha256",-1,&s,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(s,1,rel.c_str(),-1,SQLITE_TRANSIENT);
  sqlite3_bind_int64(s,2,(sqlite3_int64)size);
  sqlite3_bind_int64(s,3,(sqlite3_int64)modified);
  sqlite3_bind_text(s,4,sha256.c_str(),-1,SQLITE_TRANSIENT);
  const bool ok=sqlite3_step(s)==SQLITE_DONE; sqlite3_finalize(s); return ok;
}
}
