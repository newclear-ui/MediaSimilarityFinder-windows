#include "video_fingerprint.h"
#include "video_sampling.h"
#include "video_structure.h"
#include "temporal_anchor.h"
#include "video_sampling_planner.h"
#include "fingerprint.h"
#include "similarity.h"
#include "path_utils.h"
#include "gpu_backend.h"
#include <sqlite3.h>
#include <cstring>
#include <string>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <chrono>
#include <cstdlib>
#include <array>
#include <cctype>
namespace msf {
static sqlite3* VDB(void* p){return reinterpret_cast<sqlite3*>(p);}
static std::string quickIdentity(const std::string& path){std::ifstream f(path_from_utf8(path),std::ios::binary);if(!f)return{};unsigned char b[65536];f.read(reinterpret_cast<char*>(b),sizeof(b));const std::size_t n=static_cast<std::size_t>(f.gcount());std::uint64_t h=1469598103934665603ULL;for(std::size_t i=0;i<n;++i){h^=b[i];h*=1099511628211ULL;}return std::to_string(h);}
// 0.9.4.159 (P2): reusable DTW-row workspace for video_similarity().
// The rows used to allocate hamming/ssim (+ pa/pb/map/out on GPU-gated
// rows) on EVERY row; with n x m candidate pairs this heap churn dominated
// matching overhead on longer kept fingerprints. Buffers are reused across
// rows and calls with identical math and order, so scores are unchanged.
// One instance per worker thread: scan_pipeline fans candidate pairs out
// over an async pool, so a shared static would race.
struct VideoSimWorkspace{
  std::vector<double> hamming, ssim, out;
  std::vector<std::uint8_t> pa, pb;
  // 0.9.4.178 (P2): block-coalesced SSIM row precompute. Reused buffers,
  // same allocation policy as the row workspace above.
  std::vector<double> blockHam, candScores;
  std::vector<std::size_t> rowStart, rowCount, candCols, gpuRow, gpuCol, gpuRef;
};
static VideoSimWorkspace& simWorkspace(){ thread_local VideoSimWorkspace ws; return ws; }
// 0.9.4.168 (decision: V3 adopted, legacy behind MSF_VIDEO_KEPT=legacy).
// The kept-selection method joins the cache identity, so rows built under
// the other method miss and rebuild once (same mechanism as the 0.9.4.156
// policy column; no format/engine bump for the switch).
static bool videoKeptLegacy(){
  const char* v=std::getenv("MSF_VIDEO_KEPT");
  return v && std::string(v)=="legacy";
}
// 0.9.4.171 (V cohort sampling): structured sampling joins the cache
// identity ONLY when it is actually consumed (opt-in). Default policy
// without MSF_VIDEO_STRUCTURE=full returns the legacy string
// byte-identically, so default caches never rebuild for this change.
std::string videoKeptPolicyId(const VideoPolicy& p) {
  if (videoKeptLegacy()) return p.policyId() + "+var";
  if (!videoStructuredSamplingEnabled(p)) return p.policyId() + "+seg";
  // Structured path: long-form window intervals change the probe plan, so
  // they join the identity. FNV-1a over the same rendering policyId()
  // uses, plus the two long intervals.
  std::string s = p.policyId();
  s += "|struct:";
  s += std::to_string(p.longStructIntervalSec);
  s += "|";
  s += std::to_string(p.longPreciseIntervalSec);
  std::uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  char buf[32];
  const char* hex = "0123456789abcdef";
  buf[0] = 's';
  buf[1] = 't';
  buf[2] = 'r';
  buf[3] = 'u';
  buf[4] = 'c';
  buf[5] = 't';
  buf[6] = ':';
  for (int i = 0; i < 8; ++i) buf[7 + i] = hex[(h >> (60 - i * 4)) & 0xF];
  buf[15] = '\0';
  return p.policyId() + "+" + std::string(buf);
}
static std::string keptPolicyId(const VideoPolicy& p) { return videoKeptPolicyId(p); }
bool VideoFingerprintEngine::preparePersistentStatements() const{
 sqlite3* db=VDB(cacheDb_); if(!db)return false;
  const char* loadSql="SELECT duration,payload FROM video_fingerprint_cache WHERE path=? AND size=? AND modified=? AND quick_hash=? AND cache_version=? AND policy=?";
  const char* saveSql="INSERT INTO video_fingerprint_cache(path,size,modified,quick_hash,duration,step_count,cache_version,policy,payload) VALUES(?,?,?,?,?,?,?,?,?) ON CONFLICT(path) DO UPDATE SET size=excluded.size,modified=excluded.modified,quick_hash=excluded.quick_hash,duration=excluded.duration,step_count=excluded.step_count,cache_version=excluded.cache_version,policy=excluded.policy,payload=excluded.payload";
 sqlite3_stmt* load=nullptr; sqlite3_stmt* save=nullptr;
 if(sqlite3_prepare_v2(db,loadSql,-1,&load,nullptr)!=SQLITE_OK)return false;
 if(sqlite3_prepare_v2(db,saveSql,-1,&save,nullptr)!=SQLITE_OK){sqlite3_finalize(load);return false;}
 loadStmt_=load; saveStmt_=save; return true;
}
void VideoFingerprintEngine::finalizePersistentStatements() const{
 if(loadStmt_){sqlite3_finalize(reinterpret_cast<sqlite3_stmt*>(loadStmt_));loadStmt_=nullptr;}
 if(saveStmt_){sqlite3_finalize(reinterpret_cast<sqlite3_stmt*>(saveStmt_));saveStmt_=nullptr;}
}
bool VideoFingerprintEngine::openPersistentCache(const std::string& path) const{
 std::lock_guard<std::mutex> lock(dbMutex_);
 finalizePersistentStatements();
 if(cacheDb_){sqlite3_close(VDB(cacheDb_));cacheDb_=nullptr;}
 sqlite3* db=nullptr;
 if(sqlite3_open(path.c_str(),&db)!=SQLITE_OK){if(db)sqlite3_close(db);return false;}
 cacheDb_=db;
 sqlite3_busy_timeout(db,5000);
 if(sqlite3_exec(db,"PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY;",nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);cacheDb_=nullptr;return false;}
  const char* createSql="CREATE TABLE IF NOT EXISTS video_fingerprint_cache(path TEXT PRIMARY KEY,size INTEGER NOT NULL,modified INTEGER NOT NULL,quick_hash TEXT NOT NULL DEFAULT '',duration REAL NOT NULL,step_count INTEGER NOT NULL,payload BLOB NOT NULL); CREATE INDEX IF NOT EXISTS idx_vfc_stamp ON video_fingerprint_cache(size,modified);";
 if(sqlite3_exec(db,createSql,nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);cacheDb_=nullptr;return false;}
 // 0.9.2.26 cache entries have no algorithm/version discriminator. Add it once;
 // legacy rows are deliberately invalidated below rather than trusted silently.
 bool hasVersion=false;
 sqlite3_stmt* info=nullptr;
 if(sqlite3_prepare_v2(db,"PRAGMA table_info(video_fingerprint_cache)",-1,&info,nullptr)==SQLITE_OK){
   while(sqlite3_step(info)==SQLITE_ROW){const unsigned char* n=sqlite3_column_text(info,1);if(n&&std::strcmp(reinterpret_cast<const char*>(n),"cache_version")==0){hasVersion=true;break;}}
   sqlite3_finalize(info);
 }
  if(!hasVersion){
    if(sqlite3_exec(db,"ALTER TABLE video_fingerprint_cache ADD COLUMN cache_version INTEGER NOT NULL DEFAULT 0;",nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);cacheDb_=nullptr;return false;}
  }
  bool hasQuick=false;
  if(sqlite3_prepare_v2(db,"PRAGMA table_info(video_fingerprint_cache)",-1,&info,nullptr)==SQLITE_OK){
    while(sqlite3_step(info)==SQLITE_ROW){const unsigned char* n=sqlite3_column_text(info,1);if(n&&std::strcmp(reinterpret_cast<const char*>(n),"quick_hash")==0){hasQuick=true;break;}}
    sqlite3_finalize(info);
  }
  if(!hasQuick && sqlite3_exec(db,"ALTER TABLE video_fingerprint_cache ADD COLUMN quick_hash TEXT NOT NULL DEFAULT '';",nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);cacheDb_=nullptr;return false;}
 // 0.9.4.156 (V workstream): sampling-policy discriminator. Pre-existing
 // rows get 'legacy' and can never match a real policy, so fingerprints
 // built under one sampling policy are never reused by another. No cache
 // version bump and no purge: old rows stay valid for nobody, new rows
 // carry their policy.
 bool hasPolicy=false;
 if(sqlite3_prepare_v2(db,"PRAGMA table_info(video_fingerprint_cache)",-1,&info,nullptr)==SQLITE_OK){
  while(sqlite3_step(info)==SQLITE_ROW){const unsigned char*n=sqlite3_column_text(info,1);if(n&&std::strcmp(reinterpret_cast<const char*>(n),"policy")==0)hasPolicy=true;}
  sqlite3_finalize(info);
 }
 if(!hasPolicy && sqlite3_exec(db,"ALTER TABLE video_fingerprint_cache ADD COLUMN policy TEXT NOT NULL DEFAULT 'legacy';",nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);cacheDb_=nullptr;return false;}
  const std::string purgeSql="DELETE FROM video_fingerprint_cache WHERE cache_version != "+std::to_string(kCacheFormatVersion)+";";
  if(sqlite3_exec(db,purgeSql.c_str(),nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);cacheDb_=nullptr;return false;}
 return preparePersistentStatements();
}
void VideoFingerprintEngine::closePersistentCache() const{
 std::lock_guard<std::mutex> lock(dbMutex_); finalizePersistentStatements(); if(cacheDb_){sqlite3_close(VDB(cacheDb_));cacheDb_=nullptr;}
}
bool VideoFingerprintEngine::loadPersistent(const std::string&p,std::uint64_t sz,std::uint64_t mt,VideoFingerprint&o,VideoCropFingerprint* crop) const{
   const std::string quick=quickIdentity(p); std::lock_guard<std::mutex> lock(dbMutex_); if(!cacheDb_)return false;
  sqlite3_stmt* s=reinterpret_cast<sqlite3_stmt*>(loadStmt_); if(!s)return false;
  sqlite3_reset(s); sqlite3_clear_bindings(s);
   const std::string polLoad=keptPolicyId(videoPolicy_);
 sqlite3_bind_text(s,1,p.c_str(),-1,SQLITE_TRANSIENT);sqlite3_bind_int64(s,2,(sqlite3_int64)sz);sqlite3_bind_int64(s,3,(sqlite3_int64)mt);sqlite3_bind_text(s,4,quick.c_str(),-1,SQLITE_TRANSIENT);sqlite3_bind_int(s,5,kCacheFormatVersion);sqlite3_bind_text(s,6,polLoad.c_str(),-1,SQLITE_TRANSIENT);
  bool ok=false;
  if(sqlite3_step(s)==SQLITE_ROW){
   o.duration=sqlite3_column_double(s,0);const auto*n=(const unsigned char*)sqlite3_column_blob(s,1);int bytes=sqlite3_column_bytes(s,1);
    if(n&&bytes>=sizeof(std::uint32_t)){const char*cur=(const char*)n;
     std::uint32_t count=0;std::memcpy(&count,cur,sizeof(count));cur+=sizeof(count);
     const std::size_t frameBytes=sizeof(count)+count*(sizeof(double)+2*sizeof(std::uint64_t));
     // v5 layout: v4 (frames, 6 crops, sceneCount, scenes) + thumbCount + thumbs.
     const std::size_t headNeed=frameBytes+6*sizeof(std::uint64_t)+sizeof(std::uint32_t);
     const std::size_t thumbBytes=count*(std::size_t)VideoFingerprint::kThumbSize*VideoFingerprint::kThumbSize;
     if(headNeed<=(std::size_t)bytes){
      o.timestamps.resize(count);o.hashes.resize(count);o.mirrorHashes.resize(count);
      for(std::uint32_t i=0;i<count;++i){std::memcpy(&o.timestamps[i],cur,sizeof(double));cur+=sizeof(double);std::memcpy(&o.hashes[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);std::memcpy(&o.mirrorHashes[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);}
      std::memcpy(&o.crop4x3,cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);std::memcpy(&o.crop1x1,cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);std::memcpy(&o.crop9x16,cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
      std::memcpy(&o.mirrorCrop4x3,cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);std::memcpy(&o.mirrorCrop1x1,cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);std::memcpy(&o.mirrorCrop9x16,cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
      std::uint32_t sceneCount=0;std::memcpy(&sceneCount,cur,sizeof(std::uint32_t));cur+=sizeof(std::uint32_t);
      if(sceneCount<=count&&(std::size_t)bytes>=headNeed+sceneCount*sizeof(double)){o.sceneChanges.resize(sceneCount);for(std::uint32_t i=0;i<sceneCount;++i){std::memcpy(&o.sceneChanges[i],cur,sizeof(double));cur+=sizeof(double);}}
      // Thumbs are optional-but-strict: absent (thumbCount 0, e.g. rows written
      // before thumbs existed ??none in practice since v5 bumps the version)
      // means Hamming-only scoring; present must match the frame count 1:1.
      o.thumb48.clear();
      std::uint32_t thumbCount=0;
      const char* end=(const char*)n+bytes;
      if(cur+sizeof(thumbCount)<=end){
        std::memcpy(&thumbCount,cur,sizeof(thumbCount));cur+=sizeof(thumbCount);
        if(thumbCount>0){
          if(thumbCount==count&&(std::size_t)(end-cur)>=thumbBytes){
            o.thumb48.assign((const std::uint8_t*)cur,(const std::uint8_t*)cur+thumbBytes);
            cur+=thumbBytes;
          } else { sqlite3_reset(s);sqlite3_clear_bindings(s);return false; }
        }
      }
      ok=!o.hashes.empty();
      if(ok&&crop){
        VideoCropFingerprint c;
        std::uint32_t cropCount=0;
        if(cur+sizeof(cropCount)>end){ ok=false; }
        else {
          std::memcpy(&cropCount,cur,sizeof(cropCount));cur+=sizeof(cropCount);
          const std::size_t cropNeed=(std::size_t)cropCount*6*sizeof(std::uint64_t)+sizeof(std::uint32_t);
          if(cropCount>count||(std::size_t)(end-cur)<cropNeed){ ok=false; }
          else {
            c.a4x3.resize(cropCount);c.a1x1.resize(cropCount);c.a9x16.resize(cropCount);
            c.mirrorA4x3.resize(cropCount);c.mirrorA1x1.resize(cropCount);c.mirrorA9x16.resize(cropCount);
            for(std::uint32_t i=0;i<cropCount;++i){
              std::memcpy(&c.a4x3[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
              std::memcpy(&c.a1x1[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
              std::memcpy(&c.a9x16[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
              std::memcpy(&c.mirrorA4x3[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
              std::memcpy(&c.mirrorA1x1[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
              std::memcpy(&c.mirrorA9x16[i],cur,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
            }
            std::uint32_t cropTsCount=0;std::memcpy(&cropTsCount,cur,sizeof(cropTsCount));cur+=sizeof(cropTsCount);
            if(cropTsCount!=cropCount||(std::size_t)(end-cur)<(std::size_t)cropTsCount*sizeof(double)){ ok=false; }
            else {
              c.timestamps.resize(cropTsCount);
              for(std::uint32_t i=0;i<cropTsCount;++i){std::memcpy(&c.timestamps[i],cur,sizeof(double));cur+=sizeof(double);}
              if(cur!=end){ ok=false; }
              else *crop=std::move(c);
            }
          }
        }
      }
     }
   }
  }
sqlite3_reset(s);sqlite3_clear_bindings(s);return ok;
}
void VideoFingerprintEngine::savePersistent(const std::string&p,std::uint64_t sz,std::uint64_t mt,const VideoFingerprint&f,const VideoCropFingerprint* crop) const{
  const std::string quick=quickIdentity(p); std::lock_guard<std::mutex>lock(dbMutex_);if(!cacheDb_||f.hashes.empty()||f.timestamps.size()!=f.hashes.size())return;
  const std::uint32_t count=(std::uint32_t)f.hashes.size();const std::uint32_t sceneCount=(std::uint32_t)f.sceneChanges.size();
  const std::size_t thumbBytes=count*(std::size_t)VideoFingerprint::kThumbSize*VideoFingerprint::kThumbSize;
  const bool hasThumbs=(f.thumb48.size()==thumbBytes);
  const std::uint32_t thumbCount=hasThumbs?count:0;
  std::uint32_t cropCount=0;
  if(crop){
    const std::size_t n0=crop->a4x3.size();
    if(n0>0&&n0<=count&&crop->a1x1.size()==n0&&crop->a9x16.size()==n0&&crop->mirrorA4x3.size()==n0&&crop->mirrorA1x1.size()==n0&&crop->mirrorA9x16.size()==n0&&crop->timestamps.size()==n0) cropCount=(std::uint32_t)n0;
  }
  std::vector<unsigned char> blob(sizeof(count)+count*(sizeof(double)+2*sizeof(std::uint64_t))+6*sizeof(std::uint64_t)+sizeof(sceneCount)+sceneCount*sizeof(double)+sizeof(thumbCount)+(hasThumbs?thumbBytes:0)+sizeof(cropCount)+cropCount*6*sizeof(std::uint64_t)+sizeof(std::uint32_t)+cropCount*sizeof(double));
  char*cur=(char*)blob.data();std::memcpy(cur,&count,sizeof(count));cur+=sizeof(count);for(std::uint32_t i=0;i<count;++i){std::memcpy(cur,&f.timestamps[i],sizeof(double));cur+=sizeof(double);std::memcpy(cur,&f.hashes[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);const auto mh=(i<f.mirrorHashes.size()?f.mirrorHashes[i]:0);std::memcpy(cur,&mh,sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);}const std::uint64_t crops[]={f.crop4x3,f.crop1x1,f.crop9x16,f.mirrorCrop4x3,f.mirrorCrop1x1,f.mirrorCrop9x16};for(auto h:crops){std::memcpy(cur,&h,sizeof(h));cur+=sizeof(h);}std::memcpy(cur,&sceneCount,sizeof(sceneCount));cur+=sizeof(sceneCount);for(std::uint32_t i=0;i<sceneCount;++i){std::memcpy(cur,&f.sceneChanges[i],sizeof(double));cur+=sizeof(double);}std::memcpy(cur,&thumbCount,sizeof(thumbCount));cur+=sizeof(thumbCount);if(hasThumbs){std::memcpy(cur,f.thumb48.data(),thumbBytes);cur+=thumbBytes;}
  std::memcpy(cur,&cropCount,sizeof(cropCount));cur+=sizeof(cropCount);
  for(std::uint32_t i=0;i<cropCount;++i){
    std::memcpy(cur,&crop->a4x3[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
    std::memcpy(cur,&crop->a1x1[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
    std::memcpy(cur,&crop->a9x16[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
    std::memcpy(cur,&crop->mirrorA4x3[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
    std::memcpy(cur,&crop->mirrorA1x1[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
    std::memcpy(cur,&crop->mirrorA9x16[i],sizeof(std::uint64_t));cur+=sizeof(std::uint64_t);
  }
  const std::uint32_t cropTsCount=cropCount;
  std::memcpy(cur,&cropTsCount,sizeof(cropTsCount));cur+=sizeof(cropTsCount);
  for(std::uint32_t i=0;i<cropCount;++i){std::memcpy(cur,&crop->timestamps[i],sizeof(double));cur+=sizeof(double);}
  sqlite3_stmt*s=reinterpret_cast<sqlite3_stmt*>(saveStmt_);if(!s)return;sqlite3_reset(s);sqlite3_clear_bindings(s);sqlite3_bind_text(s,1,p.c_str(),-1,SQLITE_TRANSIENT);sqlite3_bind_int64(s,2,(sqlite3_int64)sz);sqlite3_bind_int64(s,3,(sqlite3_int64)mt);const std::string polSave=keptPolicyId(videoPolicy_);
sqlite3_bind_text(s,4,quick.c_str(),-1,SQLITE_TRANSIENT);sqlite3_bind_double(s,5,f.duration);sqlite3_bind_int(s,6,(int)count);sqlite3_bind_int(s,7,kCacheFormatVersion);sqlite3_bind_text(s,8,polSave.c_str(),-1,SQLITE_TRANSIENT);sqlite3_bind_blob(s,9,blob.data(),(int)blob.size(),SQLITE_TRANSIENT);sqlite3_step(s);sqlite3_reset(s);sqlite3_clear_bindings(s);
}
VideoFingerprintEngine::~VideoFingerprintEngine(){closePersistentCache();}
// 0.9.4.167 (V3): segmented kept-frame selection.
// 0.9.4.168 (decision): segmented is the production default; the legacy
// variance-ranked path stays only behind MSF_VIDEO_KEPT=legacy (rollback).
// See videoKeptLegacy()/keptPolicyId() above: the method joins the cache
// identity, so switching methods rebuilds once instead of mixing rows.
static std::vector<char> selectKeptSegmented(const std::vector<VideoFrame>& frames32,
                                             const std::vector<double>& frameSd,
                                             std::size_t keptTarget){
  std::vector<char> keep(frames32.size(),0);
  if(frames32.empty()||keptTarget==0) return keep;
  // Segments cover [first,last] sample times (not the file duration), so
  // every sample belongs to exactly one segment even when the tail target
  // was excused by the endpoint tolerance.
  std::size_t nSeg=std::min<std::size_t>(4,keptTarget);
  const double t0=frames32.front().timestamp;
  const double t1=frames32.back().timestamp;
  auto segOf=[&](std::size_t i)->std::size_t{
    if(t1<=t0||nSeg<=1) return 0;
    double f=(frames32[i].timestamp-t0)/(t1-t0);
    std::size_t s=(std::size_t)(f*(double)nSeg);
    return s<nSeg?s:nSeg-1;
  };
  std::size_t kept=0;
  for(std::size_t s=0;s<nSeg&&kept<keptTarget;++s){
    std::size_t best=frames32.size(); double bestSd=-1.0;
    for(std::size_t i=0;i<frames32.size();++i){
      if(keep[i]||segOf(i)!=s) continue;
      if(frames32[i].gray.size()!=1024) continue;
      const double sd=(i<frameSd.size())?frameSd[i]:0.0;
      if(sd>bestSd){bestSd=sd;best=i;}
    }
    if(best<frames32.size()){keep[best]=1;++kept;}
  }
  if(kept<keptTarget){
    std::vector<std::size_t> rest;
    for(std::size_t i=0;i<frames32.size();++i)
      if(!keep[i]&&frames32[i].gray.size()==1024) rest.push_back(i);
    std::sort(rest.begin(),rest.end(),[&](std::size_t a,std::size_t b){
      const double sa=(a<frameSd.size())?frameSd[a]:0.0;
      const double sb=(b<frameSd.size())?frameSd[b]:0.0;
      if(sa!=sb) return sa>sb; return a<b; });
    for(std::size_t i:rest){ if(kept>=keptTarget) break; keep[i]=1; ++kept; }
  }
  return keep;
}
static void processVideoFrames(const std::vector<VideoFrame>& frames32, const std::vector<VideoFrame>& frames96, double duration, VideoFingerprint& built, VideoCropFingerprint* crops, GpuBackend* gpu, std::atomic<bool>* gpuActivity, VideoBuildStats* stats, std::size_t keptTarget, const VideoStructure* structure = nullptr){
  const auto fpT0=std::chrono::steady_clock::now();
  built.duration=duration;
  constexpr double kMinVariance=6.0; constexpr std::size_t kFloorRatio=30;
  const auto selectT0=std::chrono::steady_clock::now();
  std::vector<char> keep(frames32.size(),1);
  std::vector<double> frameSd(frames32.size(),0.0);
  std::size_t nVar=0;for(const auto&f:frames32){double s=0;for(unsigned char v:f.gray)s+=v;const double m=s/(f.gray.empty()?1:(double)f.gray.size());double sq=0;for(unsigned char v:f.gray){double dv=(double)v-m;sq+=dv*dv;}const double sd=f.gray.empty()?0.0:std::sqrt(sq/f.gray.size());frameSd[nVar]=sd;if(sd<kMinVariance)keep[nVar]=0;++nVar;}
  // 0.9.4.167 (V3): experimental segmented selection.
  // 0.9.4.168 (decision): segmented is the production default; legacy runs
  // only under MSF_VIDEO_KEPT=legacy. The legacy path below stays
  // byte-identical to 0.9.4.156 behavior for rollback.
  // 0.9.4.171 (V cohort sampling): when the caller supplies a usable
  // structure (structured opt-in with confidence >= floor), windows
  // follow detected boundaries with a variance floor on fill and a soft
  // target (fewer than keptTarget is valid). Otherwise fall back to the
  // uniform segmented path byte-identically (directive §6/§8).
  if(!videoKeptLegacy() && keptTarget>0 && !frames32.empty()){
   bool usedWindows=false;
   if(structure && structure->probed){
     std::vector<char> sk=selectKeptStructured(frames32,frameSd,keptTarget,*structure,&usedWindows);
     if(usedWindows){
       keep=std::move(sk);
       if(stats) stats->structWindows=(int)structure->segments.size();
     } else {
       keep=selectKeptSegmented(frames32,frameSd,keptTarget);
       if(stats) stats->structWindows=0;
     }
   } else {
     keep=selectKeptSegmented(frames32,frameSd,keptTarget);
     if(stats && structure) stats->structWindows=0;
   }
  } else {
  std::size_t kept=0;for(char k:keep)if(k)++kept;
  if(frames32.size()&&kept*100/frames32.size()<kFloorRatio) keep.assign(frames32.size(),1);
  // 0.9.4.156: kept-frame soft target (V workstream). Trim only when the
  // variance floor already passes: rank by per-frame stddev, drop the
  // flattest, rebuild chronologically so DTW keeps time order. The floor
  // rule above wins ties: degenerate inputs keep everything instead.
  if(keptTarget>0){
   std::size_t keptNow=0;for(char k:keep)if(k)++keptNow;
   if(keptNow>keptTarget&&frames32.size()&&keptNow*100/frames32.size()>=kFloorRatio){
    std::vector<std::size_t> idx;idx.reserve(frames32.size());
    for(std::size_t i=0;i<keep.size();++i) if(keep[i]) idx.push_back(i);
    std::sort(idx.begin(),idx.end(),[&](std::size_t a,std::size_t b){return frameSd[a]>frameSd[b];});
    idx.resize(keptTarget);
    std::sort(idx.begin(),idx.end());
    std::vector<char> trimmed(keep.size(),0);
    for(std::size_t i:idx) trimmed[i]=1;
    keep.swap(trimmed);
   }
  }
  } // end legacy variance path (0.9.4.156 behavior, production default)
   if(stats) stats->selectMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-selectT0).count();
   const auto phashT0=std::chrono::steady_clock::now();
   std::vector<double> ts; std::vector<std::uint64_t> hs, mhs; std::vector<std::uint8_t> thumbs;
   std::vector<PerceptualHashPair> pairs(frames32.size()); std::vector<char> pairReady(frames32.size(),0);
   const bool gpuRequested=gpu!=nullptr;
   if(gpuRequested){
     // 0.9.4.159 (P2): size the pHash staging buffers once. The loop below
     // used to regrow packed/mirrored incrementally; values and order are
     // unchanged, only the reallocations are gone.
     std::size_t stageCount=0; for(char k:keep) if(k) ++stageCount;
     std::vector<std::size_t> map; std::vector<std::uint8_t> packed;
     map.reserve(stageCount); packed.reserve(stageCount*1024);
     for(std::size_t i=0;i<frames32.size();++i){
       const auto& f=frames32[i];
       if(!keep[i]||f.width!=32||f.height!=32||f.gray.size()!=1024) continue;
       map.push_back(i); packed.insert(packed.end(),f.gray.begin(),f.gray.end());
     }
     const std::size_t requested=256;
     std::size_t batch=requested; const auto safe=gpu->recommendedBatchSize(requested); if(safe>0) batch=safe;
     // 0.9.4.176: one H2D + one DCT produces both normal and mirrored hashes
     // (CPU parity: same DCT, odd-horizontal sign flip for the mirror).
     std::vector<std::uint64_t> normalBuf, mirrorBuf;
     for(std::size_t base=0;base<map.size();base+=batch){
       const std::size_t n=std::min(batch,map.size()-base);
       normalBuf.resize(n); mirrorBuf.resize(n);
       const auto t0=std::chrono::steady_clock::now();
       if(gpuActivity) gpuActivity->store(true,std::memory_order_relaxed);
       const bool pairOk=gpu->hashBatchPair(packed.data()+base*1024,n,normalBuf.data(),mirrorBuf.data());
       if(gpuActivity) gpuActivity->store(false,std::memory_order_relaxed);
       const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
       if(stats) stats->gpuMs+=ms;
       for(std::size_t k=0;k<n;++k){
         const auto i=map[base+k];
         if(pairOk){ pairs[i]={normalBuf[k],mirrorBuf[k]}; pairReady[i]=1; }
       }
       if(stats){ if(pairOk) stats->gpuUsed=true; else stats->gpuFallback=true; }
     }
     if(stats && map.empty()) stats->gpuFallback=true;
   }
  constexpr int kT = VideoFingerprint::kThumbSize;
   // 0.9.4.161 (P1): CPU pHash compute time only; GPU-covered frames add 0.
   double cpuHashMs=0;
   for(std::size_t i=0;i<frames32.size();++i){if(!keep[i])continue;const auto&f=frames32[i];ts.push_back(f.timestamp);{PerceptualHashPair hp; if(pairReady[i]){hp=pairs[i];} else {const auto ht0=std::chrono::steady_clock::now(); hp=perceptual_hash_pair(f.gray,f.width,f.height); cpuHashMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-ht0).count();} hs.push_back(hp.normal);mhs.push_back(hp.mirrored);}
    const std::size_t base=thumbs.size(); thumbs.resize(base+(std::size_t)kT*kT,0);
    if(i<frames96.size()){const auto&cf=frames96[i];
      if(cf.width==96&&cf.height==96&&(int)cf.gray.size()==96*96){
        for(int y=0;y<kT;++y)for(int x=0;x<kT;++x){
          const std::uint8_t* p=&cf.gray[(std::size_t)(y*2)*96+x*2];
          thumbs[base+(std::size_t)y*kT+x]=(std::uint8_t)((p[0]+p[1]+p[96]+p[97]+2)>>2);
        }
      }
    }
  }
  built.thumb48=std::move(thumbs);
  if(stats) stats->phashCpuMs=cpuHashMs;
  for(std::size_t i=1;i<ts.size();++i){double sim=hash_similarity(hs[i-1],hs[i]);if(sim<25.0)built.sceneChanges.push_back(ts[i]);}
  built.timestamps=std::move(ts); built.hashes=std::move(hs); built.mirrorHashes=std::move(mhs);
  if(stats) stats->phashWallMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-phashT0).count();
  const auto cropT0=std::chrono::steady_clock::now();
  if(crops){ crops->timestamps.reserve(built.hashes.size()); crops->a4x3.reserve(built.hashes.size()); crops->a1x1.reserve(built.hashes.size()); crops->a9x16.reserve(built.hashes.size()); crops->mirrorA4x3.reserve(built.hashes.size()); crops->mirrorA1x1.reserve(built.hashes.size()); crops->mirrorA9x16.reserve(built.hashes.size()); }
  for(std::size_t i=0;i<frames96.size()&&i<keep.size();++i){if(!keep[i])continue;const auto&cf=frames96[i];GrayImage g;g.width=cf.width;g.height=cf.height;g.pixels=cf.gray;auto c=cropFingerprints(g);built.crop4x3^=c.a4x3;built.crop1x1^=c.a1x1;built.crop9x16^=c.a9x16;built.mirrorCrop4x3^=c.mirrorA4x3;built.mirrorCrop1x1^=c.mirrorA1x1;built.mirrorCrop9x16^=c.mirrorA9x16;
    if(crops){ crops->timestamps.push_back(i<frames32.size()?frames32[i].timestamp:cf.timestamp); crops->a4x3.push_back(c.a4x3); crops->a1x1.push_back(c.a1x1); crops->a9x16.push_back(c.a9x16); crops->mirrorA4x3.push_back(c.mirrorA4x3); crops->mirrorA1x1.push_back(c.mirrorA1x1); crops->mirrorA9x16.push_back(c.mirrorA9x16); }
  }
  if(stats){
    stats->cropMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cropT0).count();
    stats->fingerprintMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-fpT0).count();
  }
}
// 0.9.4.156: stored comparison policy (GUI Video tab). Set once per scan
// before parallel analyze; read-only during the scan.
void VideoFingerprintEngine::setVideoPolicy(const VideoPolicy& p) const{ videoPolicy_=p; }

// 0.9.4.184: adaptive video-decode selection helpers.
// 0.9.4.185: per-type policy buckets + repeated median probe + actual use.
static bool sameProbeFrames(const std::vector<VideoFrame>& a,const std::vector<VideoFrame>& b){
  if(a.size()!=b.size()) return false;
  for(std::size_t i=0;i<a.size();++i){
    if(a[i].width!=b[i].width||a[i].height!=b[i].height||a[i].gray.size()!=b[i].gray.size()) return false;
    if(std::abs(a[i].timestamp-b[i].timestamp)>1e-6) return false;
    if(a[i].gray!=b[i].gray) return false;
  }
  return true;
}
std::string videoDecodeBucketKey(const VideoInfo& info){
  std::string raw;
  raw.reserve(info.codec.size());
  for(char c: info.codec) raw.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  std::string codec;
  auto has=[&](const char* s){ return raw.find(s)!=std::string::npos; };
  if(has("h264") || has("avc")) codec="h264";
  else if(has("hevc") || has("h265")) codec="hevc";
  else if(has("av1") || has("dav1d")) codec="av1";
  else if(has("vp9")) codec="vp9";
  else if(has("vp8")) codec="vp8";
  else if(has("mpeg4")) codec="mpeg4";
  else if(has("mpeg2")) codec="mpeg2";
  else{
    for(char c: raw){
      if((c>='a'&&c<='z')||(c>='0'&&c<='9')) codec.push_back(c);
      else if((c=='_'||c=='-') && !codec.empty() && codec.back()!='_') codec.push_back('_');
    }
    if(codec.empty()) codec="unknown";
  }
  const int shortSide=std::min(info.width,info.height);
  std::string band;
  if(shortSide<=0) band="unknown";
  else if(shortSide<=480) band="sd";
  else if(shortSide<=1080) band="hd";
  else band="uhd";
  std::string key=codec+"_"+band;
  if(info.bitDepth>8) key+="_10";
  return key;
}
bool videoDecodeProbeEligible(const VideoInfo& info){
  if(!(info.duration>=8.0) || info.width<=0 || info.height<=0) return false;
  return std::min(info.width,info.height)>=360;
}
static double median3(const std::array<double,3>& v){
  std::array<double,3> a=v;
  std::sort(a.begin(),a.end());
  return a[1];
}
void VideoFingerprintEngine::setAdaptiveDecodeConfig(bool gpuEnabled,
    const std::vector<VideoDecodeProfile>& knownBuckets,bool legacyProfileKnown,bool legacyPreferHardware) const{
  std::lock_guard<std::mutex> lk(decodeMutex_);
  decodeAdaptive_=true;
  decodeGpuEnabled_=gpuEnabled;
  decodeLegacyKnown_=legacyProfileKnown;
  decodeLegacyPreferHardware_=legacyPreferHardware;
  decodePrepared_=false;
  decodeProbeBusy_=false;
  decodeBucketPref_.clear();
  decodeBucketState_.clear();
  decodeProbeResults_.clear();
  decodeBucketUsage_.clear();
  decodePathKey_.clear();
  if(gpuEnabled){
    for(const auto& b: knownBuckets)
      if(videoDecodeBucketUsable(b)) decodeBucketPref_[b.key]=b.preferHardware;
  }
}
std::vector<VideoDecodeProbeResult> VideoFingerprintEngine::takeDecodeProbeResults() const{
  std::lock_guard<std::mutex> lk(decodeMutex_);
  std::vector<VideoDecodeProbeResult> out=std::move(decodeProbeResults_);
  decodeProbeResults_.clear();
  return out;
}
void VideoFingerprintEngine::prepareAdaptiveDecode(const std::vector<std::string>& paths,
    const std::atomic<bool>* cancel) const{
  bool adaptive=false,gpuEnabled=true,legacyKnown=false,legacyPrefer=true;
  {
    std::lock_guard<std::mutex> lk(decodeMutex_);
    adaptive=decodeAdaptive_;
    gpuEnabled=decodeGpuEnabled_;
    legacyKnown=decodeLegacyKnown_;
    legacyPrefer=decodeLegacyPreferHardware_;
    decodePrepared_=true;
  }
  if(!adaptive || !gpuEnabled) return;
  const char* env=std::getenv("MSF_VIDEO_HW");
  if(env && *env) return;
  if(!VideoDecoder::probeHwDevice()) return;
  struct Candidate { std::string key,path; VideoInfo info; };
  std::vector<Candidate> candidates;
  for(const auto& path: paths){
    if(cancel && cancel->load(std::memory_order_relaxed)) return;
    VideoDecoder d;
    d.setForceSoftware(true);
    if(!d.open(path)) continue;
    VideoInfo info;
    const bool ok=d.info(info);
    d.close();
    if(!ok) continue;
    const std::string key=videoDecodeBucketKey(info);
    const bool eligible=videoDecodeProbeEligible(info);
    bool queued=false;
    {
      std::lock_guard<std::mutex> lk(decodeMutex_);
      decodePathKey_[path]=key;
      if(eligible && !decodeBucketPref_.count(key) && !decodeBucketState_.count(key)){
        decodeBucketState_[key]=4; // queued for pre-scan probe
        queued=true;
      }
    }
    if(queued) candidates.push_back(Candidate{key,path,info});
  }
  for(const auto& c: candidates){
    if(cancel && cancel->load(std::memory_order_relaxed)){
      std::lock_guard<std::mutex> lk(decodeMutex_);
      decodeBucketState_[c.key]=3;
      return;
    }
    VideoDecodeProbeResult pr=probeDecodeBackends(c.path,c.info,c.key);
    bool prefer=legacyKnown?legacyPrefer:true;
    if(pr.valid) prefer=pr.preferHardware;
    {
      std::lock_guard<std::mutex> lk(decodeMutex_);
      if(pr.valid){
        decodeBucketPref_[c.key]=prefer;
        decodeProbeResults_.push_back(pr);
        decodeBucketState_[c.key]=2;
      } else {
        decodeBucketState_[c.key]=3;
      }
    }
  }
}
std::vector<std::pair<std::string,VideoDecodeBucketUsage>> VideoFingerprintEngine::takeDecodeBucketUsage() const{
  std::lock_guard<std::mutex> lk(decodeMutex_);
  std::vector<std::pair<std::string,VideoDecodeBucketUsage>> out;
  out.reserve(decodeBucketUsage_.size());
  for(const auto& kv: decodeBucketUsage_) out.emplace_back(kv.first,kv.second);
  decodeBucketUsage_.clear();
  return out;
}
VideoDecodeProbeResult VideoFingerprintEngine::probeDecodeBackends(const std::string& path,
    const VideoInfo& info,const std::string& key) const{
  VideoDecodeProbeResult r;
  r.key=key;
  r.reason="not_run";
  if(!VideoDecoder::probeHwDevice()){ r.reason="no_hw_device"; return r; }
  r.backend=VideoDecoder::probeHwBackend();
  if(!videoDecodeProbeEligible(info)){ r.reason="ineligible"; return r; }
  const double span=std::min(4.0,info.duration);
  const std::vector<double> ts{0.0,span*0.25,span*0.5,span*0.75,span};
  struct RunResult {
    bool ok=false; bool hwUsed=false; double ms=0.0; std::size_t decoded=0;
    std::string backend, err;
    std::vector<VideoFrame> f96,f32;
  };
  auto run=[&](bool forceSw)->RunResult{
    RunResult rr;
    const auto t0=std::chrono::steady_clock::now();
    VideoDecoder d;
    if(forceSw) d.setForceSoftware(true);
    if(!d.open(path)){ rr.err="open_failed"; return rr; }
    VideoInfo ti;
    if(!d.info(ti)){ d.close(); rr.err="info_failed"; return rr; }
    const bool ok=d.framesAt96Plus32(ts,rr.f96,rr.f32,nullptr,&rr.decoded,nullptr,nullptr);
    rr.hwUsed=d.hwUsed();
    if(rr.hwUsed) rr.backend=d.hwBackend();
    d.close();
    rr.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    if(!ok||rr.f96.empty()||rr.f32.empty()){ rr.err="decode_failed"; return rr; }
    rr.ok=true;
    return rr;
  };
  std::array<double,3> hwTimes{},swTimes{},hwFpsRuns{},swFpsRuns{};
  bool parityOk=true;
  int frames=0;
  int hwOkCount=0, swOkCount=0;
  for(int i=0;i<3;++i){
    RunResult hw,sw;
    if((i%2)==0){ hw=run(false); sw=run(true); }
    else { sw=run(true); hw=run(false); }
    if(!sw.ok){ r.reason=sw.err.empty()?"sw_failed":"sw_"+sw.err; return r; }
    if(sw.hwUsed){ r.reason="sw_used_hw"; return r; }
    swTimes[(std::size_t)swOkCount]=sw.ms;
    swFpsRuns[(std::size_t)swOkCount]=sw.decoded>0?(double)sw.decoded*1000.0/sw.ms:0.0;
    ++swOkCount;
    if(hw.ok && hw.hwUsed){
      if(i==0){ frames=(int)hw.f96.size(); if(!hw.backend.empty()) r.backend=hw.backend; }
      hwTimes[(std::size_t)hwOkCount]=hw.ms;
      hwFpsRuns[(std::size_t)hwOkCount]=hw.decoded>0?(double)hw.decoded*1000.0/hw.ms:0.0;
      ++hwOkCount;
      if(!sameProbeFrames(hw.f96,sw.f96)||!sameProbeFrames(hw.f32,sw.f32)) parityOk=false;
    }
  }
  if(swOkCount!=3){ r.reason="sw_incomplete"; return r; }
  const double swMs=median3(swTimes);
  if(!(swMs>0.0)||!std::isfinite(swMs)){ r.reason="invalid_timing"; return r; }
  if(hwOkCount==0){
    // HW never produced a frame for this type (unsupported codec/profile on
    // this machine). Persist an explicit software bucket so later files skip
    // repeated failed HW attempts; no parity claim is made without HW frames.
    if(swMs<10.0){ r.reason="too_fast_to_measure"; return r; }
    r.valid=true;
    r.hwUsed=false;
    r.parityOk=false;
    r.frames=frames>0?frames:5;
    r.runs=3;
    r.hwMs=0.0; r.swMs=swMs;
    r.hwFps=0.0; r.swFps=median3(swFpsRuns);
    r.preferHardware=false;
    r.reason="hw_not_used_sw";
    return r;
  }
  if(hwOkCount!=3){
    r.reason="hw_inconsistent";
    return r;
  }
  const double hwMs=median3(hwTimes);
  if(!(hwMs>0.0)||!std::isfinite(hwMs)){ r.reason="invalid_timing"; return r; }
  // Too-fast comparisons are noise-dominated; do not persist a decision.
  if(hwMs+swMs<10.0){ r.reason="too_fast_to_measure"; return r; }
  r.valid=true;
  r.hwUsed=true;
  r.parityOk=parityOk;
  r.frames=frames;
  r.runs=3;
  r.hwMs=hwMs; r.swMs=swMs;
  r.hwFps=median3(hwFpsRuns); r.swFps=median3(swFpsRuns);
  r.preferHardware = parityOk && (hwMs*1.05 <= swMs);
  r.reason = !parityOk ? "parity_mismatch" : (r.preferHardware ? "hw_faster" : "sw_faster_or_close");
  return r;
}
bool VideoFingerprintEngine::openDecoderWithDecodePolicy(const std::string& path,VideoDecoder& d,
    VideoInfo& info,const std::atomic<bool>* cancel,double* openMs) const{
  bool adaptive=false,gpuEnabled=true;
  bool preForceSw=false;
  {
    std::lock_guard<std::mutex> lk(decodeMutex_);
    adaptive=decodeAdaptive_;
    gpuEnabled=decodeGpuEnabled_;
    if(adaptive){
      if(!gpuEnabled) preForceSw=true;
      else {
        const char* env=std::getenv("MSF_VIDEO_HW");
        if(!(env && *env)){
          auto kit=decodePathKey_.find(path);
          auto pit=(kit!=decodePathKey_.end())?decodeBucketPref_.find(kit->second):decodeBucketPref_.end();
          if(kit!=decodePathKey_.end() && pit!=decodeBucketPref_.end())
            preForceSw=!pit->second;
          else if(decodeLegacyKnown_ && !decodeLegacyPreferHardware_)
            preForceSw=true;
        }
      }
    }
  }
  if(preForceSw) d.setForceSoftware(true);
  double totalOpenMs=0.0;
  auto timedOpen=[&]()->bool{
    const auto t0=std::chrono::steady_clock::now();
    const bool ok=d.open(path);
    totalOpenMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    return ok;
  };
  auto addOpenMs=[&](){ if(openMs) *openMs+=totalOpenMs; };
  if(!timedOpen()){ addOpenMs(); return false; }
  if(!d.info(info)){ d.close(); addOpenMs(); return false; }
  bool forceSw=false;
  if(!resolveDecodeMode(path,info,cancel,forceSw)){ d.close(); addOpenMs(); return false; }
  if(forceSw && !preForceSw && d.hardwarePathActive()){
    d.close();
    d.setForceSoftware(true);
    if(!timedOpen() || !d.info(info)){ d.close(); addOpenMs(); return false; }
  } else if(forceSw && !preForceSw){
    // Already on the software path (no HW device or HW open fallback).
    d.setForceSoftware(true);
  }
  addOpenMs();
  return true;
}
bool VideoFingerprintEngine::resolveDecodeMode(const std::string& path,const VideoInfo& info,
    const std::atomic<bool>* cancel,bool& forceSoftware) const{
  forceSoftware=false;
  bool adaptive=false,gpuEnabled=true,legacyKnown=false,legacyPrefer=true;
  {
    std::lock_guard<std::mutex> lk(decodeMutex_);
    adaptive=decodeAdaptive_;
    gpuEnabled=decodeGpuEnabled_;
    legacyKnown=decodeLegacyKnown_;
    legacyPrefer=decodeLegacyPreferHardware_;
  }
  if(!adaptive) return true;
  if(!gpuEnabled){ forceSoftware=true; return true; }
  const char* env=std::getenv("MSF_VIDEO_HW");
  if(env && *env){
    // Explicit environment override (off/d3d12va/nvdec/vulkan) keeps the
    // legacy decoder behavior; AUTO only applies when it is unset.
    return true;
  }
  if(!VideoDecoder::probeHwDevice()){ forceSoftware=true; return true; }
  const std::string key=videoDecodeBucketKey(info);
  const bool eligible=videoDecodeProbeEligible(info);
  const bool legacyForceSw=legacyKnown && !legacyPrefer;
  for(;;){
    bool doProbe=false;
    {
      std::unique_lock<std::mutex> lk(decodeMutex_);
      if(cancel && cancel->load(std::memory_order_relaxed)) return false;
      auto pit=decodeBucketPref_.find(key);
      if(pit!=decodeBucketPref_.end()){ forceSoftware=!pit->second; return true; }
      auto sit=decodeBucketState_.find(key);
      if(sit!=decodeBucketState_.end() && sit->second==1){
        decodeCv_.wait(lk,[&]{ return decodeBucketState_[key]!=1; });
        continue;
      }
      if(sit!=decodeBucketState_.end() && sit->second==3){
        // Probe was inconclusive/too noisy for this bucket this scan: keep
        // the legacy fallback for the rest of the scan and retry next scan.
        forceSoftware=legacyForceSw;
        return true;
      }
      if(!eligible || decodePrepared_){
        // Tiny/short first files never decide the bucket policy. After the
        // scan-level pre-probe, an unknown bucket (e.g. metadata open failed
        // during pre-scan) also falls back instead of probing under load;
        // the next scan's pre-scan will consider it.
        forceSoftware=legacyForceSw;
        return true;
      }
      if(decodeProbeBusy_){
        // Serialize probes so another bucket's probe does not contaminate
        // this timing. Workers without a probe wait briefly (once per bucket).
        decodeCv_.wait(lk,[&]{ return !decodeProbeBusy_; });
        continue;
      }
      decodeProbeBusy_=true;
      decodeBucketState_[key]=1;
      doProbe=true;
    }
    if(doProbe){
      VideoDecodeProbeResult pr=probeDecodeBackends(path,info,key);
      bool prefer=legacyKnown?legacyPrefer:true; // invalid probe = preserve legacy
      if(pr.valid) prefer=pr.preferHardware;
      {
        std::lock_guard<std::mutex> lk(decodeMutex_);
        decodeProbeBusy_=false;
        if(pr.valid){
          decodeBucketPref_[key]=prefer;
          decodeProbeResults_.push_back(pr);
          decodeBucketState_[key]=2;
        } else {
          decodeBucketState_[key]=3;
        }
      }
      decodeCv_.notify_all();
      forceSoftware=pr.valid?!prefer:legacyForceSw;
      return true;
    }
  }
}
void VideoFingerprintEngine::recordDecodeBucketUsage(const std::string& key,bool hwUsed,
    int hwFallbacks,double decodeMs) const{
  if(key.empty()) return;
  std::lock_guard<std::mutex> lk(decodeMutex_);
  if(!decodeAdaptive_) return;
  VideoDecodeBucketUsage& u=decodeBucketUsage_[key];
  ++u.files;
  if(hwUsed){ ++u.hwFiles; u.hwDecodeMs+=decodeMs; }
  else u.swDecodeMs+=decodeMs;
  if(hwFallbacks>0) u.hwFallbacks+=hwFallbacks;
}

bool VideoFingerprintEngine::build(const std::string&p,VideoFingerprint&o,GpuBackend* gpu,std::atomic<bool>* gpuActivity,VideoBuildStats* stats,
                              const std::atomic<bool>* cancel)const{
  // Cooperative cancel (0.9.4.78): a Stop landing mid-sweep stops at frame
  // boundaries instead of decoding to the last timestamp. Checked here, in
  // the frame loop (framesAt), and nowhere else: single-frame callers
  // (thumbnails) stay untouched.
  if(cancel && cancel->load(std::memory_order_relaxed)) return false;
  // NOTE: p is UTF-8. Build the path with path_from_utf8 first: constructing
  // fs::path from a narrow string throws on Windows when the name holds
  // characters outside the ANSI code page (observed terminate() on Korean
  // filenames), even when an error_code is supplied.
  std::error_code ec; const fs::path fp=path_from_utf8(p);
  if(!std::filesystem::exists(fp,ec))return false; const auto sz=std::filesystem::file_size(fp,ec);if(ec)return false;const auto mt=(std::uint64_t)std::filesystem::last_write_time(fp,ec).time_since_epoch().count();if(ec)return false;
  auto noteCacheHit = [&](const VideoFingerprint& cached){
    // Cache hit: nothing was decoded this run (decoded 0 is measured), the
    // sample-plan intent is unknown (engine reports it as not provided), and
    // kept equals the cached hash count.
    if(stats){ stats->cacheHit=true; stats->decodedFrames=0;
      stats->keptFrames=cached.hashes.size(); stats->sampledFrames=0; }
  };
  const auto cacheLoadT0=std::chrono::steady_clock::now();
  double cacheLoadMs=0;
  auto finishCacheLoad=[&](){
    cacheLoadMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cacheLoadT0).count();
  };
  if(memoryLookup(p,sz,mt,o,nullptr,false)){ finishCacheLoad(); if(stats) stats->cacheLoadMs+=cacheLoadMs; noteCacheHit(o); return true; }
  VideoCropFingerprint preservedCrop;
  if(loadPersistent(p,sz,mt,o,&preservedCrop)){ finishCacheLoad(); if(stats) stats->cacheLoadMs+=cacheLoadMs; memoryStore(p,sz,mt,o,&preservedCrop); noteCacheHit(o); return true;}
  if(loadPersistent(p,sz,mt,o,nullptr)){ finishCacheLoad(); if(stats) stats->cacheLoadMs+=cacheLoadMs; memoryStore(p,sz,mt,o,nullptr); noteCacheHit(o); return true;}
  finishCacheLoad(); if(stats) stats->cacheLoadMs+=cacheLoadMs;
  VideoDecoder d; VideoInfo i;
  double openMs=0.0;
  d.setForceIncomplete(forceIncomplete_);
  if(!openDecoderWithDecodePolicy(p,d,i,cancel,&openMs)){
    if(stats) stats->openMs+=openMs;
    return false;
  }
  if(stats) stats->openMs+=openMs;
  VideoFingerprint built;
  // 0.9.4.156 (V workstream): short-form interval rides the uniform sweep
  // (<=60 s).
  // 0.9.4.171 (V cohort sampling, directive §4-§5): structured probe plan
  // is opt-in (MSF_VIDEO_STRUCTURE=full or non-default long-form GUI
  // intervals). Default stays byte-identical to the legacy tier ladder;
  // stored long-form intervals were previously propagated + telemetry
  // only and are now consumed on the structured path.
  const bool cohortStructured = videoStructuredSamplingEnabled(videoPolicy_);
  const int cohortId = msf::videoCohortForDuration(i.duration);
  const std::size_t keptTarget=(std::size_t)videoPolicy_.keptTarget[(std::size_t)cohortId < 8 ? cohortId : 7];
  auto plan=make_cohort_plan(i.duration,videoPolicy_,cohortStructured);
  // 0.9.4.173 (TemporalAnchorV2, directive §7): a single sequential sweep
  // serves the V3 fingerprint and the anchor index together. The anchor plan
  // merges into the sweep ONLY when armed (non-LegacyV3 strategy plus
  // MSF_VIDEO_ANCHOR=1). V3 consumes exactly its own plan timestamps
  // afterwards, so an unarmed build is byte-identical and an armed build
  // keeps the V3 fingerprint identical too: the sweep is sequential and
  // deterministic, so the same target sees the same frame either way.
  const bool anchorArmed = videoPolicy_.readStrategy != VideoReadStrategy::LegacyV3 &&
                           temporalAnchorEnabled();
  std::vector<double> sweepTs = plan.timestamps;
  // Bitmask parallel to sweepTs: 1 = V3 sample, 2 = anchor sample.
  // Coinciding timestamps serve BOTH (identical frame copied to each side),
  // so the union anchor index is exactly the separate-sweep anchor index.
  std::vector<char> sweepIsAnchor;
  if (anchorArmed && !plan.timestamps.empty()) {
    const auto ap = buildTemporalAnchorPlan(i.duration);
    std::vector<double> merged; std::vector<char> isA;
    merged.reserve(plan.timestamps.size() + ap.size());
    isA.reserve(plan.timestamps.size() + ap.size());
    std::size_t a = 0, b = 0;
    while (a < plan.timestamps.size() || b < ap.size()) {
      const double ta = a < plan.timestamps.size() ? plan.timestamps[a] : 1e18;
      const double tb = b < ap.size() ? ap[b] : 1e18;
      if (std::abs(tb - ta) < 1e-3) {
        merged.push_back(ta); isA.push_back(3); ++a; ++b;
      } else if (ta < tb) {
        merged.push_back(ta); isA.push_back(1); ++a;
      } else {
        merged.push_back(tb); isA.push_back(2); ++b;
      }
    }
    sweepTs.swap(merged); sweepIsAnchor.swap(isA);
  }
  std::vector<VideoFrame> frames32, frames96;
  // E-3B: adaptive sampling planner. The production default stays sequential;
  // the planner is enabled only by an explicit environment switch so that a
  // controlled validation can run without changing shipped behaviour.
  //
  // Order matters and is enforced by the code below: the planner classifies, the
  // executor produces the samples, and a REJECTED candidate is never used. The
  // executor contract guarantees a candidate is only produced when it provably
  // matches production, so a fallback here can never be hiding a mismatch.
  bool sparseUsed=false;
  double sparseElapsedMs=0.0;
  // 0.9.4.155: honestly-decoded frame count for VideoBuildStats.
  // Sequential path from the sweep itself; sparse path from the
  // executor stats (SparseSeekStats.decoded, same receive_frame basis).
  std::size_t decodedCount=0; long long sparseDecoded=0;
  // 0.9.4.164 (P2): decode anomaly count for telemetry. Sparse path errors
  // stay in the planner stats (SparseSeekStats); the sequential sweep
  // reports rejected packets and non-EOF read errors here.
  // 0.9.4.166 (P1): NOPTS fallback count travels with the error count.
  std::size_t sweepErrors=0, sweepNopts=0;
  {
    const char* mode=std::getenv("MSF_VIDEO_SAMPLING");
    const bool plannerOn = mode && std::strcmp(mode,"off")!=0;
    const bool forced    = mode && std::strcmp(mode,"forced-sparse")==0;
    // 0.9.4.183: explicit validation-only candidate mode. It exercises the
    // repaired exact-sparse/sample-only executor on eligible codecs without
    // changing the default RefuseAll policy or the enabled-by-default path.
    const bool sparseCandidate = mode && std::strcmp(mode,"sparse-candidate")==0;
    if(sparseCandidate){
      const std::string codec=d.codecName();
      // The executor carries its own landing/completeness contract and falls
      // back to the sequential sweep when it returns false. GOP confidence is
      // not used to pick files here (validation measures the candidate across
      // all eligible files); telemetry marks the decision as unverified.
      // 0.9.4.187 (G2): blocked codecs carry their explicit gate decision and
      // reason (HEVC -> SequentialPreferred/HEVCFallback, AV1 ->
      // SparseSeekUnavailable/SparseUnsupported) instead of a generic reason.
      const SparseCandidateGate gate = sparseCandidateGate(codec);
      const bool attempt = gate.allowed && !anchorArmed;
      if(stats){
        stats->planDecision=(int)(attempt ? gate.decision
                                          : (gate.allowed ? SamplingDecision::SequentialPreferred
                                                          : gate.decision));
        stats->planReason=(int)(gate.allowed ? SamplingReason::ExactnessUnverified : gate.reason);
      }
      if(attempt){
        SparseSeekStats ss;
        const auto spT0=std::chrono::steady_clock::now();
        const bool spOk=d.framesAt96Plus32ExactSparse(plan.timestamps,frames96,frames32,&ss,cancel,&sweepErrors,&sweepNopts);
        sparseElapsedMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-spT0).count();
        if(spOk){
          sparseUsed=true; sparseDecoded=ss.decoded;
          if(stats){ stats->planSparseAccepted=true; stats->planSparseSeeks=ss.seeks;
                     stats->planSparseDecoded=ss.decoded; stats->planSparseLandingViolations=ss.landingViolations; }
        } else {
          if(cancel && cancel->load(std::memory_order_relaxed)){ d.close(); return false; }
          if(stats){
            stats->planSparseRejected=true;
            stats->planSparseSeeks=ss.seeks; stats->planSparseDecoded=ss.decoded;
            stats->planSparseLandingViolations=ss.landingViolations;
          }
        }
      }
    } else if(plannerOn){
      SamplingPlanInputs in;
      // Taken from the already-open decoder so the file is not opened twice.
      in.codec = d.codecName();
      in.durationSec=i.duration; in.fps=i.fps; in.width=i.width; in.height=i.height;
      in.sampleCount=plan.timestamps.size();
      // The container index is a COST ESTIMATE ONLY. It is reported as
      // Estimated, never Known: index granularity depends on the muxer, and
      // for the 4K H.264 sample the index implied ~109 frames while the decoded
      // I-frames implied ~120. Claiming Known there would have let the planner
      // act on a number the evidence does not support. Only a value corroborated
      // against decoded I-frames may be Known, and that costs a decode.
      in.gopFrames=d.gopFramesFromIndex();
      in.gopConfidence = in.gopFrames>0.0 ? GopConfidence::Estimated : GopConfidence::Unavailable;
      const SamplingPlanResult res = planSampling(in);
      if(stats){ stats->planDecision=(int)res.decision; stats->planReason=(int)res.reason; }
      // forced-sparse is a DIAGNOSTIC mode: it bypasses the cost decision but
      // NOT the exactness policy and NOT the executor contract. An inexact
      // attempt is still rejected, and a codec with no production-parity proof
      // is still refused even here, so the diagnostic can reproduce the E-2A/E-2B
      // disagreement without being able to ship it.
      const bool wantSparse = (forced || res.decision==SamplingDecision::SparseSeekCandidate)
                              && canExactSparseSeek(in);
      if(wantSparse){
        SparseSeekStats ss;
        const auto spT0=std::chrono::steady_clock::now();
        const bool spOk=d.framesAt96Plus32ExactSparse(plan.timestamps,frames96,frames32,&ss,cancel,&sweepErrors,&sweepNopts);
        sparseElapsedMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-spT0).count();
        if(spOk){
          sparseUsed=true; sparseDecoded=ss.decoded;
          if(stats){ stats->planSparseAccepted=true; stats->planSparseSeeks=ss.seeks;
                     stats->planSparseDecoded=ss.decoded; stats->planSparseLandingViolations=ss.landingViolations; }
        } else if(cancel && cancel->load(std::memory_order_relaxed)){ d.close(); return false;
        } else if(stats){
          stats->planSparseRejected=true;
          stats->planSparseSeeks=ss.seeks; stats->planSparseDecoded=ss.decoded;
          stats->planSparseLandingViolations=ss.landingViolations;
        }
      }
    } else if(stats){
      stats->planDecision=(int)SamplingDecision::SequentialPreferred;
      stats->planReason=(int)SamplingReason::PlannerDisabled;
    }
  }
  // 0.9.4.161 (P1): time the sweep itself (decode + grayscale convert).
  const auto sweepT0=std::chrono::steady_clock::now();
  if(sparseUsed){ decodedCount=(std::size_t)sparseDecoded; }
  else if(!d.framesAt96Plus32(sweepTs,frames96,frames32,cancel,&decodedCount,&sweepErrors,&sweepNopts)){
    // 0.9.4.170 (F-2): a pre-emit HW download failure restarts the sweep in
    // software once. Identical pixels or a clean failure — never a mixed
    // HW/SW sample set.
    if(d.hwFailedPreEmit() && !(cancel && cancel->load(std::memory_order_relaxed))){
      if(stats) ++stats->hwFallbacks;
      decodedCount=0; sweepErrors=0; sweepNopts=0;
      if(d.reopenSoftware() && d.framesAt96Plus32(sweepTs,frames96,frames32,cancel,&decodedCount,&sweepErrors,&sweepNopts)){
        // recovered in software below
      } else { d.close(); return false; }
    } else { d.close(); return false; }
  }
  // 0.9.4.173: split the merged sweep back into V3 frames (consumed below,
  // byte-identical to the unmerged sweep) and anchor frames (V2 input).
  // Sparse-planner runs never merge, so anchor stays off there.
  // Emission is prefix-preserving: every non-excused target (in order) gets
  // exactly one frame, and only trailing endpoint-tolerance targets may be
  // excused (framesAt fails loudly otherwise). So emitted[0..m) maps to
  // sweepTs[0..m) — never by raw index over the full plan.
  std::vector<VideoFrame> anchor32;
  if(anchorArmed && !sparseUsed && !sweepIsAnchor.empty()){
    if(frames32.size() > sweepTs.size() || frames96.size() != frames32.size()){ d.close(); return false; }
    std::vector<VideoFrame> v96, v32;
    v96.reserve(plan.timestamps.size()); v32.reserve(plan.timestamps.size());
    for(std::size_t k=0;k<frames32.size();++k){
      // Bit 2 (anchor) copies; bit 1 (V3) moves. Coinciding timestamps (3)
      // feed both sides with the identical frame.
      if(sweepIsAnchor[k] & 2) anchor32.push_back(frames32[k]);
      if(sweepIsAnchor[k] & 1){ v96.push_back(std::move(frames96[k])); v32.push_back(std::move(frames32[k])); }
    }
    frames96.swap(v96); frames32.swap(v32);
  }
  const double sweepMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-sweepT0).count()+sparseElapsedMs;
  // 0.9.4.158 (P0/P1): the decoder owns the completeness contract (cancel,
  // truncation, decode errors, EOF flush/drain, endpoint tail tolerance),
  // so a true result is used as-is. The store below is still guarded: a
  // Stop landing between the last decoded frame and the cache write must
  // not persist anything.
  if(cancel && cancel->load(std::memory_order_relaxed)){d.close();return false;}
  // Single-sweep decode: one 96x96 pass, 32x32 derived in software. The second
  // full-file sweep cost ~50% of build time on decode-bound files (each sweep
  // is a single sequential decode, never one seek per timestamp).
  // 0.9.4.167 (V2): structure probe, diagnostic (MSF_VIDEO_STRUCTURE=1)
  // and structured sampling input (MSF_VIDEO_STRUCTURE=full).
  // Runs on the already-decoded 96x96 frames: no extra decode. The
  // structured kept selection consumes it with a confidence fallback
  // (directive §6); the report-only path never changes the fingerprint.
  VideoStructure cohortStruct;
  bool haveStruct=false;
  if(videoStructureProbeEnabled()){
    cohortStruct=probeVideoStructure(frames96,i.duration);
    haveStruct=true;
    if(stats){
      stats->structProbed=cohortStruct.probed;
      stats->structSegments=(int)cohortStruct.segments.size();
      stats->structConfidence=cohortStruct.confidence;
    }
  }
   processVideoFrames(frames32,frames96,i.duration,built,nullptr,gpu,gpuActivity,stats,keptTarget,haveStruct?&cohortStruct:nullptr);
  // 0.9.4.173 (TemporalAnchorV2, directive §7): the anchor index is built
  // from the SAME sweep's frames (no second decode). Only when armed; the
  // V3 fingerprint above is already final and untouched.
  TemporalAnchorIndex anchorIdx;
  bool haveAnchor=false;
  if(anchorArmed && !sparseUsed && !anchor32.empty()){
    const auto at0=std::chrono::steady_clock::now();
    anchorIdx=makeTemporalAnchorIndex(anchor32,i.duration);
    haveAnchor=anchorIdx.built;
    if(stats && haveAnchor){ stats->anchorBuilt=true; stats->anchorFrames=(int)anchorIdx.seq.size();
      stats->anchorMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-at0).count(); }
  }
  if(stats){ stats->cacheHit=false; stats->decodedFrames=decodedCount;
    stats->sampledFrames=plan.timestamps.size(); stats->keptFrames=built.hashes.size(); stats->decodeMs=sweepMs; stats->decodeErrors=sweepErrors; stats->noptsFrames=sweepNopts;
    stats->cohortId=cohortId; stats->cohortStructured=cohortStructured;
    // 0.9.4.170 (F-2): hwFallbacks was already bumped on the retry path
    // above; hwCodec names the codec only for real HW use (usage record).
    stats->hwUsed=d.hwUsed(); stats->hwBackend=d.hwBackend();
    stats->forcedIncomplete=d.forcedIncomplete();
    stats->hwDownloadMs=d.sweepHwDownloadMs(); stats->swsMs=d.sweepSwsMs();
    stats->derive32Ms=d.sweepDerive32Ms();
    if(d.hwUsed()) stats->hwCodec=d.codecName();
    // 0.9.4.173: the anchor index above came from the SAME sweep (no second
    // decode). Stats report it; the memory store below carries it.
    if(haveAnchor){ stats->anchorBuilt=true; stats->anchorFrames=(int)anchorIdx.seq.size(); }
  }
  if(!built.hashes.empty())
    recordDecodeBucketUsage(videoDecodeBucketKey(i),d.hwUsed(),
                            stats?stats->hwFallbacks:d.hwFallbacks(),sweepMs);
  d.close();if(built.hashes.empty())return false;
  // 0.9.4.158 (P0): re-check cancel immediately before persisting. The sweep
  // above can take minutes on long files; a Stop in this window must leave
  // no memory or disk trace of the abandoned build.
  if(cancel && cancel->load(std::memory_order_relaxed))return false;
  const auto cacheSaveT0=std::chrono::steady_clock::now();
  memoryStore(p,sz,mt,built,nullptr,haveAnchor?&anchorIdx:nullptr);savePersistent(p,sz,mt,built,nullptr);o=std::move(built);
  if(stats) stats->cacheSaveMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cacheSaveT0).count();
  return true;
}
bool VideoFingerprintEngine::buildFull(const std::string&p,VideoFingerprint& base,VideoCropFingerprint& crop,int decodeSize) const{
  std::error_code ec2; const fs::path fp2=path_from_utf8(p);
  if(!std::filesystem::exists(fp2,ec2))return false; const auto sz2=std::filesystem::file_size(fp2,ec2);if(ec2)return false;const auto mt2=(std::uint64_t)std::filesystem::last_write_time(fp2,ec2).time_since_epoch().count();if(ec2)return false;
  if(memoryLookup(p,sz2,mt2,base,&crop,true))return true;
  VideoFingerprint b; VideoCropFingerprint c;
  if(loadPersistent(p,sz2,mt2,b,&c)){memoryStore(p,sz2,mt2,b,&c);base=std::move(b);crop=std::move(c);return true;}
  VideoDecoder d; VideoInfo i;
  d.setForceIncomplete(forceIncomplete_);
  if(!openDecoderWithDecodePolicy(p,d,i,nullptr,nullptr)) return false;
  const int size=std::max(32,std::min(192,decodeSize));
  // 0.9.4.171: buildFull follows the same cohort plan as build() so crop
  // fingerprints and base fingerprints never disagree on samples.
  const bool cohortStructuredFull=videoStructuredSamplingEnabled(videoPolicy_);
  const int cohortIdFull=msf::videoCohortForDuration(i.duration);
  const std::size_t keptTargetFull=(std::size_t)videoPolicy_.keptTarget[(std::size_t)cohortIdFull < 8 ? cohortIdFull : 7];
  auto plan=make_cohort_plan(i.duration,videoPolicy_,cohortStructuredFull);
  std::vector<VideoFrame> frames32, framesHi;
  if(size==96){
   if(!d.framesAt96Plus32(plan.timestamps,framesHi,frames32)){d.close();return false;}
  } else {
   if(!d.framesAt(plan.timestamps,32,32,frames32)){d.close();return false;}
   d.framesAt(plan.timestamps,size,size,framesHi);
  }
  d.close();
  VideoCropFingerprint cHi;
  // 0.9.4.171: structure windows apply to buildFull on the same terms as
  // build() (confidence-gated, fallback to uniform). Non-96 sizes carry
  // no 96x96 frames here, so they keep the uniform path.
  const VideoStructure* fullStruct=nullptr;
  VideoStructure fullVs;
  if(cohortStructuredFull && size==96 && videoStructureProbeEnabled()){
    fullVs=probeVideoStructure(framesHi,i.duration);
    fullStruct=&fullVs;
  }
   processVideoFrames(frames32,size==96?framesHi:std::vector<VideoFrame>(),i.duration,b,size==96?&cHi:nullptr,nullptr,nullptr,nullptr,keptTargetFull,fullStruct);
  if(size!=96){
    VideoDecoder d2;
    if(d2.open(p)){ std::vector<VideoFrame> frames96; d2.framesAt(plan.timestamps,96,96,frames96); d2.close();
      for(std::size_t k=0;k<frames96.size()&&k<b.timestamps.size();++k){ GrayImage g;g.width=frames96[k].width;g.height=frames96[k].height;g.pixels=frames96[k].gray;const auto h=cropFingerprints(g);cHi.timestamps.push_back(b.timestamps[k]);cHi.a4x3.push_back(h.a4x3);cHi.a1x1.push_back(h.a1x1);cHi.a9x16.push_back(h.a9x16);cHi.mirrorA4x3.push_back(h.mirrorA4x3);cHi.mirrorA1x1.push_back(h.mirrorA1x1);cHi.mirrorA9x16.push_back(h.mirrorA9x16); }
    }
  }
  if(b.hashes.empty())return false;
  memoryStore(p,sz2,mt2,b,&cHi);savePersistent(p,sz2,mt2,b,&cHi);base=std::move(b);crop=std::move(cHi);return true;
}
// 0.9.4.172 (TemporalAnchorV1, directive §2/§4): independent anchor-index
// build. Own sequential sweep with the anchor plan (E-3B RefuseAll stands:
// no sparse seeks); no persistent cache, no V3 fingerprint/cache touched.
// Cost is measured separately (decodeMs == full sweep here by
// construction; see directive §4.186 — fewer samples never implies less
// decode until measured).
bool VideoFingerprintEngine::buildAnchorIndex(const std::string& p,TemporalAnchorIndex& o,VideoBuildStats* stats,
                                             const std::atomic<bool>* cancel) const{
  o=TemporalAnchorIndex();
  if(cancel && cancel->load(std::memory_order_relaxed)) return false;
  std::error_code ec; const fs::path fp=path_from_utf8(p);
  if(!std::filesystem::exists(fp,ec))return false;
  VideoDecoder d; VideoInfo i;
  if(!openDecoderWithDecodePolicy(p,d,i,cancel,nullptr)) return false;
  const auto plan=buildTemporalAnchorPlan(i.duration);
  const auto t0=std::chrono::steady_clock::now();
  std::vector<VideoFrame> frames96, frames32; std::size_t decoded=0;
  const bool ok=d.framesAt96Plus32(plan,frames96,frames32,cancel,&decoded,nullptr,nullptr);
  d.close();
  if(!ok) return false;
  if(cancel && cancel->load(std::memory_order_relaxed))return false;
  o=makeTemporalAnchorIndex(frames32,i.duration);
  if(stats){ stats->anchorBuilt=o.built; stats->anchorFrames=(int)o.seq.size();
    stats->anchorMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count(); }
  return o.built;
}
bool VideoFingerprintEngine::anchorComparisonArmed() const{
  return videoPolicy_.readStrategy != VideoReadStrategy::LegacyV3 && temporalAnchorEnabled();
}
int VideoFingerprintEngine::anchorStrategyId() const{
  if(!temporalAnchorEnabled()) return 0;
  if(videoPolicy_.readStrategy==VideoReadStrategy::TemporalAnchorV1) return 1;
  if(videoPolicy_.readStrategy==VideoReadStrategy::TemporalAnchorV2) return 2;
  if(videoPolicy_.readStrategy==VideoReadStrategy::TemporalAnchorV3) return 3;
  return 0;
}
bool VideoFingerprintEngine::peekAnchorIndex(const std::string& p,std::uint64_t sz,std::uint64_t mt,TemporalAnchorIndex& o) const{
  const std::string quick=quickIdentity(p); std::lock_guard<std::mutex> lock(cacheMutex_);
  auto it=cacheMap_.find(p);
  if(it==cacheMap_.end()) return false;
  const CacheEntry& e=it->second->second;
  if(e.size!=sz||e.modified!=mt||e.quickHash!=quick||!e.hasAnchor) return false;
  cacheList_.splice(cacheList_.begin(),cacheList_,it->second);
  o=e.anchorIndex;
  return o.built;
}

void VideoFingerprintEngine::clearCache()const{std::lock_guard<std::mutex>lock(cacheMutex_);cacheMap_.clear();cacheList_.clear();}
bool VideoFingerprintEngine::peekThumb48(const std::string& p,std::vector<std::uint8_t>& gray48) const{
  constexpr std::size_t kPx=(std::size_t)VideoFingerprint::kThumbSize*VideoFingerprint::kThumbSize;
  std::error_code ec; const fs::path fp=path_from_utf8(p);
  if(!std::filesystem::exists(fp,ec))return false; const auto sz=std::filesystem::file_size(fp,ec);if(ec)return false;const auto mt=(std::uint64_t)std::filesystem::last_write_time(fp,ec).time_since_epoch().count();if(ec)return false;
  const std::string quick=quickIdentity(p);
  {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    auto it=cacheMap_.find(p);
    if(it!=cacheMap_.end()){
      const CacheEntry& e=it->second->second;
      if(e.size==sz&&e.modified==mt&&e.quickHash==quick&&e.fingerprint.thumb48.size()>=kPx){
        gray48.assign(e.fingerprint.thumb48.begin(),e.fingerprint.thumb48.begin()+kPx);
        cacheList_.splice(cacheList_.begin(),cacheList_,it->second);
        return true;
      }
    }
  }
  VideoFingerprint vf;
  if(!loadPersistent(p,sz,mt,vf,nullptr)) return false;
  if(vf.thumb48.size()<kPx) return false;
  gray48.assign(vf.thumb48.begin(),vf.thumb48.begin()+kPx);
  return true;
}
std::size_t VideoFingerprintEngine::memoryCacheSize()const{std::lock_guard<std::mutex>lock(cacheMutex_);return cacheMap_.size();}
bool VideoFingerprintEngine::memoryLookup(const std::string&p,std::uint64_t sz,std::uint64_t mt,VideoFingerprint&o,VideoCropFingerprint* crop,bool needCrop) const{
  const std::string quick=quickIdentity(p); std::lock_guard<std::mutex> lock(cacheMutex_);
  auto it=cacheMap_.find(p);
  if(it==cacheMap_.end()) return false;
  CacheEntry& e=it->second->second;
  if(e.size!=sz||e.modified!=mt||e.quickHash!=quick) return false;
  if(e.policyId!=keptPolicyId(videoPolicy_)) return false;
  if(needCrop&&!e.hasCrop) return false;
  cacheList_.splice(cacheList_.begin(),cacheList_,it->second);
  o=e.fingerprint;
  if(crop&&e.hasCrop) *crop=e.crop;
  return !o.hashes.empty();
}
void VideoFingerprintEngine::memoryStore(const std::string&p,std::uint64_t sz,std::uint64_t mt,const VideoFingerprint&f,const VideoCropFingerprint* crop,const TemporalAnchorIndex* anchor) const{
  const std::string quick=quickIdentity(p); std::lock_guard<std::mutex> lock(cacheMutex_);
  auto it=cacheMap_.find(p);
  if(it!=cacheMap_.end()){
    it->second->second.size=sz; it->second->second.modified=mt; it->second->second.quickHash=quick;
    it->second->second.fingerprint=f;
    if(crop){ it->second->second.crop=*crop; it->second->second.hasCrop=true; }
    if(anchor&&anchor->built){ it->second->second.anchorIndex=*anchor; it->second->second.hasAnchor=true; }
    cacheList_.splice(cacheList_.begin(),cacheList_,it->second);
    return;
  }
  while(cacheMap_.size()>=kMemoryCacheMax){
    cacheMap_.erase(cacheList_.back().first);
    cacheList_.pop_back();
  }
  CacheEntry e; e.size=sz; e.modified=mt; e.quickHash=quick; e.fingerprint=f; e.policyId=keptPolicyId(videoPolicy_);
  if(crop){ e.crop=*crop; e.hasCrop=true; }
  if(anchor&&anchor->built){ e.anchorIndex=*anchor; e.hasAnchor=true; }
  cacheList_.emplace_front(p,std::move(e));
  cacheMap_[p]=cacheList_.begin();
}
// Scene boundaries act as stable DTW anchors: both sides being at a cut gets a
// small similarity bonus (scene cuts survive re-encodes even when frames shift).
// sceneBonus==0 keeps the legacy scoring bit-identical.
static std::vector<char> sceneFlags(const VideoFingerprint& v){
  std::vector<char> f(v.timestamps.size(),0); if(v.sceneChanges.empty()) return f;
  for(std::size_t i=0;i<v.timestamps.size();++i) for(double scc:v.sceneChanges) if(std::abs(v.timestamps[i]-scc)<1e-6){f[i]=1;break;}
  return f;
}
struct ThinPlan { bool active=false; std::vector<std::size_t> keepA, keepB; };
static double gridStep(const VideoFingerprint& v){
  if(v.timestamps.size()<2||v.hashes.empty()) return 0;
  return v.timestamps[1]-v.timestamps[0];
}
static ThinPlan planGridThin(const VideoFingerprint& a, const VideoFingerprint& b){
  ThinPlan p;
  if(a.timestamps.size()!=a.hashes.size()||b.timestamps.size()!=b.hashes.size()) return p;
  const double ia=gridStep(a), ib=gridStep(b);
  if(ia<=0||ib<=0||std::abs(ia-ib)<=1e-9) return p;
  const bool aFine=(ia<ib);
  const double k=(aFine?ib:ia)/(aFine?ia:ib);
  if(k<2||std::abs(k-std::round(k))>0.01) return p;
  const std::vector<double>& ft=aFine?a.timestamps:b.timestamps;
  const std::vector<double>& ct=aFine?b.timestamps:a.timestamps;
  std::vector<std::size_t> keep; std::vector<char> hit(ct.size(),0);
  for(std::size_t i=0;i<ft.size();++i)
    for(std::size_t j=0;j<ct.size();++j)
      if(std::abs(ft[i]-ct[j])<1e-3){ keep.push_back(i); hit[j]=1; break; }
  std::size_t core=0, hitCore=0;
  for(std::size_t j=0;j+1<ct.size();++j){ ++core; if(hit[j]) ++hitCore; }
  if(keep.size()<3||core==0||hitCore*5<core*4) return p;
  p.active=true;
  if(aFine){ p.keepA=keep; p.keepB.resize(b.hashes.size()); for(std::size_t j=0;j<p.keepB.size();++j) p.keepB[j]=j; }
  else { p.keepB=keep; p.keepA.resize(a.hashes.size()); for(std::size_t i=0;i<p.keepA.size();++i) p.keepA[i]=i; }
  return p;
}
static VideoFingerprint thinVideo(const VideoFingerprint& s, const std::vector<std::size_t>& keep){
  VideoFingerprint o; o.duration=s.duration;
  constexpr std::size_t kPx=(std::size_t)VideoFingerprint::kThumbSize*VideoFingerprint::kThumbSize;
  const bool th=(s.thumb48.size()==s.hashes.size()*kPx);
  for(auto i:keep){ if(i>=s.hashes.size()||i>=s.timestamps.size()) break;
    o.timestamps.push_back(s.timestamps[i]); o.hashes.push_back(s.hashes[i]);
    o.mirrorHashes.push_back(i<s.mirrorHashes.size()?s.mirrorHashes[i]:0);
    if(th) o.thumb48.insert(o.thumb48.end(),s.thumb48.begin()+i*kPx,s.thumb48.begin()+(i+1)*kPx);
  }
  o.crop4x3=s.crop4x3; o.crop1x1=s.crop1x1; o.crop9x16=s.crop9x16;
  o.mirrorCrop4x3=s.mirrorCrop4x3; o.mirrorCrop1x1=s.mirrorCrop1x1; o.mirrorCrop9x16=s.mirrorCrop9x16;
  o.sceneChanges=s.sceneChanges;
  return o;
}
static VideoCropFingerprint thinCrop(const VideoCropFingerprint& s, const std::vector<std::size_t>& keep){
  VideoCropFingerprint o;
  auto sub=[&](const std::vector<std::uint64_t>& v){ std::vector<std::uint64_t> r; for(auto i:keep){ if(i>=v.size()) break; r.push_back(v[i]); } return r; };
  o.a4x3=sub(s.a4x3); o.a1x1=sub(s.a1x1); o.a9x16=sub(s.a9x16);
  o.mirrorA4x3=sub(s.mirrorA4x3); o.mirrorA1x1=sub(s.mirrorA1x1); o.mirrorA9x16=sub(s.mirrorA9x16);
  for(auto i:keep){ if(i>=s.timestamps.size()) break; o.timestamps.push_back(s.timestamps[i]); }
  return o;
}
double frame_ssim(const std::uint8_t* a, const std::uint8_t* b, int w, int h){
 if(!a||!b||w<=0||h<=0) return 0;
 // MSSIM with uniform (non-Gaussian) 8x8 windows: a few thousand integer-ish
 // ops per frame pair, far below one CPU pHash. Standard C1/C2 stability
 // constants. Identical frames -> ~1; unrelated content -> low. Edge strips
 // narrower than 8px are dropped (floor windows), never stretched.
 constexpr double C1=6.5025, C2=58.5225; // (0.01*255)^2, (0.03*255)^2
 const int ww=(w/8)*8, hh=(h/8)*8;
 if(ww<=0||hh<=0) return 0;
 double acc=0; int nw=0;
 for(int wy=0;wy<hh;wy+=8)for(int wx=0;wx<ww;wx+=8){
  double sx=0,sy=0,sxx=0,syy=0,sxy=0;
  for(int dy=0;dy<8;++dy)for(int dx=0;dx<8;++dx){
   const double x=(double)a[(wy+dy)*w+wx+dx], y=(double)b[(wy+dy)*w+wx+dx];
   sx+=x; sy+=y; sxx+=x*x; syy+=y*y; sxy+=x*y;
  }
  const double mx=sx/64.0, my=sy/64.0;
  const double vx=sxx/64.0-mx*mx, vy=syy/64.0-my*my, cv=sxy/64.0-mx*my;
  const double num=(2*mx*my+C1)*(2*cv+C2), den=(mx*mx+my*my+C1)*(vx+vy+C2);
  acc+=(den>0?num/den:1.0); ++nw;
 }
 if(!nw) return 0;
 return std::clamp(acc/nw,0.0,1.0);
}
// 0.9.4.169 (V4 diagnostic): MSF_VIDEO_DUMP_MATRIX=<file> appends one block per
// scored pair: x/y timestamps (x = shorter side) and the n*m cell matrices
// ham (pre-SSIM max over mirror variants), ssim (-1 = not computed) and
// final (post-blend, what the DTW sees). Off unless the variable is set.
static void dumpSimMatrix(const char* path,const VideoFingerprint& x,const VideoFingerprint& y,double thr,
                          const std::vector<double>& ham,const std::vector<double>& ssim,const std::vector<double>& fin){
  static std::mutex mu; std::lock_guard<std::mutex> lk(mu);
  std::ofstream f(path,std::ios::app); if(!f) return;
  const std::size_t n=x.hashes.size(), m=y.hashes.size();
  f<<"# pair n="<<n<<" m="<<m<<" threshold="<<thr<<" (x=shorter side)\n";
  f<<"tx"; for(std::size_t i=0;i<n;++i) f<<'\t'<<(i<x.timestamps.size()?x.timestamps[i]:-1.0); f<<"\n";
  f<<"ty"; for(std::size_t j=0;j<m;++j) f<<'\t'<<(j<y.timestamps.size()?y.timestamps[j]:-1.0); f<<"\n";
  const std::pair<const char*,const std::vector<double>*> blocks[3]={{"ham",&ham},{"ssim",&ssim},{"final",&fin}};
  for(const auto& b:blocks){ f<<"["<<b.first<<"]\n";
    for(std::size_t i=0;i<n;++i){ for(std::size_t j=0;j<m;++j){ if(j) f<<'\t'; f<<(*b.second)[i*m+j]; } f<<"\n"; } }
}
double video_similarity(const VideoFingerprint&a,const VideoFingerprint&b,const VideoSimilarityOptions& options){
  if(a.hashes.empty()||b.hashes.empty())return 0;const double threshold=std::clamp(options.thresholdPercent,0.0,100.0),gap=std::max(0.0,options.gapPenalty),tol=std::max(0.0,options.timeToleranceSeconds),bonus=std::max(0.0,options.sceneBonus);
  if(options.stats) ++options.stats->scoredPairs;
  ThinPlan tp=planGridThin(a,b);
  VideoFingerprint a2,b2; const VideoFingerprint *pa=&a,*pb=&b;
  if(tp.active){ a2=thinVideo(a,tp.keepA); b2=thinVideo(b,tp.keepB); pa=&a2; pb=&b2; }
  const auto&x=(pa->hashes.size()<=pb->hashes.size()?*pa:*pb);const auto&y=(pa->hashes.size()<=pb->hashes.size()?*pb:*pa);const std::size_t n=x.hashes.size(),m=y.hashes.size();std::vector<double>prev(m+1),cur(m+1);double best=0;
 const std::vector<char> xa=sceneFlags(x), yb=sceneFlags(y);
 // L3 verification prep: thumbs must be 1:1 with hashes on both sides.
 // All-zero 48x48 blocks mean "no thumb" (cache predates v5, or the 96 pass
 // failed at build): those cells stay Hamming-only, i.e. legacy scoring.
 constexpr int kT=VideoFingerprint::kThumbSize; constexpr std::size_t kPx=(std::size_t)kT*kT;
 const bool useSsim=(x.thumb48.size()==n*kPx&&y.thumb48.size()==m*kPx);
 std::vector<char> xHas, yHas; std::vector<std::uint8_t> yFlip;
 if(useSsim){
  xHas.assign(n,0); yHas.assign(m,0); yFlip.resize(m*kPx);
  for(std::size_t i=0;i<n;++i){const auto* p=&x.thumb48[i*kPx]; for(std::size_t k=0;k<kPx;++k) if(p[k]){xHas[i]=1;break;}}
  for(std::size_t j=0;j<m;++j){
   const auto* p=&y.thumb48[j*kPx]; for(std::size_t k=0;k<kPx;++k) if(p[k]){yHas[j]=1;break;}
   auto* f=&yFlip[j*kPx]; for(int yy=0;yy<kT;++yy)for(int xx=0;xx<kT;++xx) f[(std::size_t)yy*kT+xx]=p[(std::size_t)yy*kT+(kT-1-xx)];
  }
 }
  // 0.9.4.159 (P2): DTW-row buffers come from the thread_local workspace
  // instead of fresh per-row allocations. Same values in the same order,
  // so scores are unchanged; only the heap churn is gone.
  // 0.9.4.167 (V4): match coverage accounting. 0.9.4.169: covered* is now
  // decided AFTER the SSIM blend (second loop), so it uses the same evidence
  // as the DTW score; raw* keeps the old pre-SSIM Hamming-only coverage.
  // Reported per pair via stats; strict gating below is diagnostic-only.
  std::vector<char> colCovered(m,0), rowCovered(n,0), rawRow(n,0), rawCol(m,0);
  const double covGate=std::max(threshold, options.coverageGate>=0?std::clamp(options.coverageGate,0.0,100.0):threshold);
  const char* dumpPath=getenv("MSF_VIDEO_DUMP_MATRIX");
  const bool dump=(dumpPath&&*dumpPath);
  std::vector<double> dumpHam, dumpSsim, dumpFin;
  if(dump){ dumpHam.assign(n*m,0); dumpSsim.assign(n*m,-1); dumpFin.assign(n*m,0); }
  VideoSimWorkspace& ws=simWorkspace();
  // 0.9.4.178 (P2): coalesce ssimBatchPair work across rows. Each row used to
  // issue its own upload/kernel/sync once it had >=8 gated cells; rows keep
  // the same gate and accounting, but eligible rows in a 32-row block are
  // packed into bounded GPU batches. Scores and DP order are unchanged.
  constexpr std::size_t kRowBlock=32;
  constexpr std::size_t kGpuPairBatch=4096;
  const bool gpuSsimPath=useSsim&&options.gpu!=nullptr;
  for(std::size_t block0=0;block0<n;block0+=kRowBlock){
   const std::size_t block1=std::min(n,block0+kRowBlock);
   if(gpuSsimPath){
    const std::size_t blockRows=block1-block0;
    ws.blockHam.resize(blockRows*m);
    ws.rowStart.resize(blockRows);
    ws.rowCount.assign(blockRows,0);
    ws.candCols.clear();
    for(std::size_t r=0;r<blockRows;++r){
     const std::size_t i=block0+r;
     ws.rowStart[r]=ws.candCols.size();
     for(std::size_t j=0;j<m;++j){
      double sim=hash_similarity(x.hashes[i],y.hashes[j]);
      std::uint64_t xm=(i<x.mirrorHashes.size()?x.mirrorHashes[i]:0), ym=(j<y.mirrorHashes.size()?y.mirrorHashes[j]:0);
      if(xm) sim=std::max(sim,hash_similarity(xm,y.hashes[j]));
      if(ym) sim=std::max(sim,hash_similarity(x.hashes[i],ym));
      if(xm&&ym) sim=std::max(sim,hash_similarity(xm,ym));
      ws.blockHam[r*m+j]=sim;
      if(sim>=threshold&&xHas[i]&&yHas[j]){ ws.candCols.push_back(j); ++ws.rowCount[r]; }
     }
    }
    ws.gpuRow.clear(); ws.gpuCol.clear(); ws.gpuRef.clear();
    for(std::size_t r=0;r<blockRows;++r){
     const std::size_t count=ws.rowCount[r];
     if(!count) continue;
     // 0.9.4.158/164 (P2) accounting stays row-equivalent: offered pairs are
     // submitted either to the small-batch CPU path or to a GPU batch below.
     if(options.stats){ options.stats->gpuPairs+=count; options.stats->gpuSubmitted+=count; }
     if(count>=8){
      const std::size_t start=ws.rowStart[r];
      for(std::size_t k=0;k<count;++k){
       ws.gpuRow.push_back(block0+r);
       ws.gpuCol.push_back(ws.candCols[start+k]);
       ws.gpuRef.push_back(start+k);
      }
     } else if(options.stats){
      options.stats->smallBatchPairs+=count;
      options.stats->gpuFallback=true;
     }
    }
    ws.candScores.assign(ws.candCols.size(),-1.0);
    for(std::size_t c0=0;c0<ws.gpuRef.size();c0+=kGpuPairBatch){
     const std::size_t cn=std::min(kGpuPairBatch,ws.gpuRef.size()-c0);
     ws.pa.resize(cn*kPx); ws.pb.resize(cn*kPx);
     for(std::size_t k=0;k<cn;++k){
      const std::size_t idx=c0+k;
      const std::size_t row=ws.gpuRow[idx], col=ws.gpuCol[idx];
      std::memcpy(ws.pa.data()+k*kPx,&x.thumb48[row*kPx],kPx);
      std::memcpy(ws.pb.data()+k*kPx,&y.thumb48[col*kPx],kPx);
     }
     ws.out.resize(cn);
     const auto t0=std::chrono::steady_clock::now();
     if(options.gpuActivity) options.gpuActivity->store(true,std::memory_order_relaxed);
     const bool ok=options.gpu->ssimBatchPair(ws.pa.data(),ws.pb.data(),static_cast<std::uint64_t>(cn),ws.out.data());
     if(options.gpuActivity) options.gpuActivity->store(false,std::memory_order_relaxed);
     if(options.stats){ options.stats->gpuMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count(); }
     if(ok){
      if(options.stats){ options.stats->gpuUsed=true; options.stats->gpuCompleted+=cn; }
      for(std::size_t k=0;k<cn;++k) ws.candScores[ws.gpuRef[c0+k]]=ws.out[k];
     } else if(options.stats){
      options.stats->failedBatchPairs+=cn;
      options.stats->gpuFallback=true;
     }
    }
   }
   for(std::size_t i=block0+1;i<=block1;++i){
    const std::size_t r=i-1-block0;
    cur[0]=0;
    ws.hamming.assign(m,0); ws.ssim.assign(m,-1);
    std::vector<double>& hamming=ws.hamming;
    std::vector<double>& ssim=ws.ssim;
    if(gpuSsimPath){
     for(std::size_t j=0;j<m;++j){
      const double sim=ws.blockHam[r*m+j];
      hamming[j]=sim;
      if(sim>=threshold){ rawRow[i-1]=1; rawCol[j]=1; }
      if(dump) dumpHam[(i-1)*m+j]=sim;
     }
     if(ws.rowCount[r]>=8){
      const std::size_t start=ws.rowStart[r];
      for(std::size_t k=0;k<ws.rowCount[r];++k){
       const double sc=ws.candScores[start+k];
       if(sc>=0.0) ssim[ws.candCols[start+k]]=100.0*sc;
      }
     }
    } else {
     for(std::size_t j=0;j<m;++j){
      double sim=hash_similarity(x.hashes[i-1],y.hashes[j]);
      std::uint64_t xm=(i-1<x.mirrorHashes.size()?x.mirrorHashes[i-1]:0), ym=(j<y.mirrorHashes.size()?y.mirrorHashes[j]:0);
      if(xm) sim=std::max(sim,hash_similarity(xm,y.hashes[j]));
      if(ym) sim=std::max(sim,hash_similarity(x.hashes[i-1],ym));
      if(xm&&ym) sim=std::max(sim,hash_similarity(xm,ym));
      hamming[j]=sim;
      if(sim>=threshold){ rawRow[i-1]=1; rawCol[j]=1; }
      if(dump) dumpHam[(i-1)*m+j]=sim;
     }
    }
    for(std::size_t j=1;j<=m;++j){
     double sim=hamming[j-1];
     if(sim>=threshold&&useSsim&&xHas[i-1]&&yHas[j-1]){
      double s=ssim[j-1];
      if(s<0){
       // 0.9.4.162 (P1): CPU fallback MSSIM time. Runs when there is no
       // GPU, the batch is sub-threshold, or ssimBatch failed.
       const auto ft0=std::chrono::steady_clock::now();
       s=100.0*std::max(frame_ssim(&x.thumb48[(i-1)*kPx],&y.thumb48[(j-1)*kPx],kT,kT),frame_ssim(&x.thumb48[(i-1)*kPx],&yFlip[(j-1)*kPx],kT,kT));
       if(options.stats) options.stats->cpuMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-ft0).count();
      }
      if(dump) dumpSsim[(i-1)*m+(j-1)]=s;
      sim=0.4*sim+0.6*s;
     }
     if(sim>=covGate){ rowCovered[i-1]=1; colCovered[j-1]=1; }
     if(dump) dumpFin[(i-1)*m+(j-1)]=sim;
     double timePenalty=0;if(i-1<x.timestamps.size()&&j-1<y.timestamps.size()&&tol>0){if(i>1&&j>1){double dx=x.timestamps[i-1]-x.timestamps[i-2];double dy=y.timestamps[j-1]-y.timestamps[j-2];double dt=std::abs(dx-dy);timePenalty=std::min(20.0,20.0*dt/tol);}}double match=(sim>=threshold?sim:sim-100.0)-timePenalty;if(bonus>0&&xa[i-1]&&yb[j-1])match+=bonus;cur[j]=std::max({0.0,prev[j-1]+match,prev[j]-gap,cur[j-1]-gap});best=std::max(best,cur[j]);
    }
    std::swap(prev,cur);
   }
  }
  // 0.9.4.167 (V4): coverage accounting (report-only by default). Short- and
  // long-side gated fractions plus the count of independent covered runs on
  // the short side (gap<=1 merged). Strict mode (MSF_VIDEO_STRICT_COVERAGE=1,
  // diagnostic: thresholds are uncalibrated placeholders, V-gate pending)
  // rejects pairs below coverage instead of scoring them.
  double covShort=0, covLong=0, rawCovS=0, rawCovL=0; std::size_t covSegs=0;
  {
    std::size_t rc=0, cc=0;
    for(char c:rowCovered) if(c) ++rc;
    for(char c:colCovered) if(c) ++cc;
    covShort=n?(double)rc/(double)n:0.0;
    covLong=m?(double)cc/(double)m:0.0;
    std::size_t rr=0, rcn=0;
    for(char r:rawRow) if(r) ++rr;
    for(char r:rawCol) if(r) ++rcn;
    rawCovS=n?(double)rr/(double)n:0.0;
    rawCovL=m?(double)rcn/(double)m:0.0;
    std::size_t gapFrames=2;
    for(std::size_t i=0;i<n;++i){
      if(rowCovered[i]){ if(gapFrames>1) ++covSegs; gapFrames=0; }
      else if(gapFrames<=1) ++gapFrames;
    }
  }
  if(options.stats){ options.stats->covShort=covShort; options.stats->covLong=covLong; options.stats->covSegments=covSegs;
    options.stats->rawCovShort=rawCovS; options.stats->rawCovLong=rawCovL; }
  if(dump) dumpSimMatrix(dumpPath,x,y,threshold,dumpHam,dumpSsim,dumpFin);
  {
    const char* strict=getenv("MSF_VIDEO_STRICT_COVERAGE");
    if(strict && std::string(strict)=="1" && (covShort<0.5 || covLong<0.2 || covSegs<1)) return 0.0;
  }
  return std::clamp(100.0*best/(100.0*n),0.0,100.0);
}

static double crop_temporal_score(const VideoFingerprint& baseA, const VideoCropFingerprint& cropA,
                                  const VideoFingerprint& baseB, const VideoCropFingerprint& cropB,
                                  const VideoSimilarityOptions& options){
  const double threshold=std::clamp(options.thresholdPercent,0.0,100.0), gap=std::max(0.0,options.gapPenalty), tol=std::max(0.0,options.timeToleranceSeconds), bonus=std::max(0.0,options.sceneBonus);
  ThinPlan tp=planGridThin(baseA,baseB);
  VideoFingerprint ba2,bb2; VideoCropFingerprint ca2,cb2;
  const VideoFingerprint *pba=&baseA,*pbb=&baseB; const VideoCropFingerprint *pca=&cropA,*pcb=&cropB;
  if(tp.active){ ba2=thinVideo(baseA,tp.keepA); bb2=thinVideo(baseB,tp.keepB); ca2=thinCrop(cropA,tp.keepA); cb2=thinCrop(cropB,tp.keepB); pba=&ba2; pbb=&bb2; pca=&ca2; pcb=&cb2; }
  const std::size_t n=std::min(pca->timestamps.size(),pba->hashes.size());
  const std::size_t m=std::min(pcb->timestamps.size(),pbb->hashes.size());
  if(!n||!m) return 0;
  const std::vector<char> xa=sceneFlags(*pba), yb=sceneFlags(*pbb);
  const std::uint64_t* ax[6]={pca->a4x3.data(),pca->a1x1.data(),pca->a9x16.data(),pca->mirrorA4x3.data(),pca->mirrorA1x1.data(),pca->mirrorA9x16.data()};
  const std::uint64_t* bx[6]={pcb->a4x3.data(),pcb->a1x1.data(),pcb->a9x16.data(),pcb->mirrorA4x3.data(),pcb->mirrorA1x1.data(),pcb->mirrorA9x16.data()};
 const int ratioOf[6]={0,1,2,0,1,2}; double globalBest=0;
 // Each crop ratio is evaluated independently. This deliberately prevents
 // arbitrary 4:3-vs-1:1 crop-to-crop matching while still allowing crop/full.
 for(int r=0;r<3;++r){
   std::vector<double> prev(m+1),cur(m+1); double best=0;
   for(std::size_t i=1;i<=n;++i){cur[0]=0;
      for(std::size_t j=1;j<=m;++j){double sim=0;
        const int ai0=r, ai1=r+3, bj0=r, bj1=r+3;
        for(int u: {ai0,ai1}) for(int v: {bj0,bj1}) if(ax[u]&&bx[v]) sim=std::max(sim,hash_similarity(ax[u][i-1],bx[v][j-1]));
        for(int u: {ai0,ai1}){if(ax[u]){sim=std::max(sim,hash_similarity(ax[u][i-1],pbb->hashes[j-1])); if(j-1<pbb->mirrorHashes.size())sim=std::max(sim,hash_similarity(ax[u][i-1],pbb->mirrorHashes[j-1]));}}
        for(int v: {bj0,bj1}){if(bx[v]){sim=std::max(sim,hash_similarity(pba->hashes[i-1],bx[v][j-1])); if(i-1<pba->mirrorHashes.size())sim=std::max(sim,hash_similarity(pba->mirrorHashes[i-1],bx[v][j-1]));}}
        double timePenalty=0;if(tol>0&&i>1&&j>1){double dx=pca->timestamps[i-1]-pca->timestamps[i-2],dy=pcb->timestamps[j-1]-pcb->timestamps[j-2];timePenalty=std::min(20.0,20.0*std::abs(dx-dy)/tol);}double match=(sim>=threshold?sim:sim-100.0)-timePenalty;if(bonus>0&&i-1<xa.size()&&j-1<yb.size()&&xa[i-1]&&yb[j-1])match+=bonus;cur[j]=std::max({0.0,prev[j-1]+match,prev[j]-gap,cur[j-1]-gap});best=std::max(best,cur[j]);
     } std::swap(prev,cur);
   }
   globalBest=std::max(globalBest,100.0*best/(100.0*n));
 }
 return std::clamp(globalBest,0.0,100.0);
}

double video_crop_similarity(const VideoFingerprint&a,const VideoCropFingerprint&ca,const VideoFingerprint&b,const VideoCropFingerprint&cb,const VideoSimilarityOptions&options){
 return std::max(video_similarity(a,b,options),crop_temporal_score(a,ca,b,cb,options));
}
}
