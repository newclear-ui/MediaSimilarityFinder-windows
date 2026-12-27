#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace msf {
struct FileState { std::string path; std::uint64_t size=0; std::int64_t modified=0; std::string quickHash; std::uint64_t fingerprint=0; int kind=0; double duration=0; std::uint64_t mirrorFingerprint=0; std::uint64_t crop4x3=0,crop1x1=0,crop9x16=0; std::uint64_t mirrorCrop4x3=0,mirrorCrop1x1=0,mirrorCrop9x16=0;
  // Analysis-outcome state. fingerprint!=0 is a completed analysis. With
  // fingerprint==0 the row is a skeleton, and this flag separates the two
  // skeleton meanings that used to be indistinguishable:
  //   false -> analysis was never completed for this content (interrupted by
  //            cancel/crash, or not yet reached). Must be retried.
  //   true  -> analysis was attempted against this exact size/modified/quickHash
  //            and produced no fingerprint. Deterministic for unchanged content,
  //            so it is not retried until the content identity changes.
  bool analysisFailed=false; };
struct ChangeSet { std::vector<FileState> unchanged, added, modified, deleted; };
// Persisted duplicate pair. Paths use the same canonical UTF-8 form as FileState.
// Stored ordered (left <= right) so a pair has exactly one row.
struct StoredMatch { std::string left, right; double percent=0; };
// Per-file scan trace (0.9.4.78, crash forensics, not verdicts). One row per
// admitted file: when the pipeline reached it (admitted_ms), when heavy work
// started (started_ms), when it settled (finished_ms) and how (outcome).
// finished_ms==0 means the outcome was never observed: the worker died or
// stalled mid-unit (interrupted), which is exactly the row a post-crash
// investigation looks for. Times are UTC milliseconds since the Unix epoch;
// the msf_scan.log prefix already carries local wall time.
struct FileTrace { std::string path; std::int64_t admittedMs=0, startedMs=0, finishedMs=0; std::string outcome; };
// Trace outcomes. 'analyzed'/'failed' are settled states; anything else with
// finished_ms!=0 settled without analysis.
class Database {
public: ~Database(); bool open(const std::string& path); void close(); bool initialize(); bool beginTransaction(); bool commitTransaction(); bool rollbackTransaction(); bool upsert(const FileState& state); bool remove(const std::string& path); bool containsUnchanged(const FileState& state) const; std::vector<FileState> all() const;
  // 0.9.4.105 (F): drop every stored row belonging to paths that left the
  // filesystem (user delete/move): the files row, match pairs touching the
  // path on either side, and the stored thumbnail — all in one transaction.
  // Returns true for empty input (nothing to do) and false on any failure
  // (rolled back).
  bool forget(const std::vector<std::string>& paths);
 // 0.9.4.116: same deletes as forget() but WITHOUT owning a transaction — the
 // caller (the scan's outer transaction) is responsible for atomicity. The
 // walk reconciliation used plain remove() (files row only), so deleted files
 // survived as match pairs and kept showing as phantom group members.
 bool forgetNoTransaction(const std::vector<std::string>& paths);
  bool saveMatches(const std::vector<StoredMatch>& matches);
  // 0.9.4.134: same wholesale replace without its own BEGIN/COMMIT, for callers
  // that must update rows and pairs in ONE transaction (forced re-verification:
  // a cancel rolls both back). Never call outside an open transaction.
  bool saveMatchesNoTransaction(const std::vector<StoredMatch>& matches);
  std::vector<StoredMatch> loadMatches() const;
  // Scan-trace writers (same-transaction, called from the scan worker thread
  // only). traceAdmit inserts/resets the row at admission; traceStart stamps
  // heavy-work start for one unit; traceFinish stamps settlement + outcome.
  bool traceAdmit(const std::string& path, std::int64_t admittedMs);
  bool traceStart(const std::string& path, std::int64_t startedMs);
  bool traceFinish(const std::string& path, std::int64_t finishedMs, const std::string& outcome);
  std::vector<FileTrace> traceUnfinished() const;
  std::vector<FileTrace> traceAll() const;
  // Slow-file log helper: admitted timestamp of one path, -1 when absent.
  std::int64_t traceAdmitted(const std::string& path) const;
  // 0.9.4.89: per-file full-content hash cache for the incremental dataset
  // fingerprint. Keyed by canonical relative path; a hit requires the stored
  // (size,modified) to match, so a content change that keeps them is the only
  // (rare) miss. Lets a rescan re-hash only changed/new files.
  bool contentHashGet(const std::string& rel, std::uint64_t size, std::int64_t modified, std::string& sha256) const;
  bool contentHashPut(const std::string& rel, std::uint64_t size, std::int64_t modified, const std::string& sha256);
 // Internal versions, independent of the 0.9.2.x build numbers ("M.m.p"):
 // engine verdict generation (match logic) and DB schema generation.
 // Missing/malformed rows read as "0.0.0" (pre-versioning).
   // 1.0.4 adds files.analysis_failed (additive column, old code still reads it).
   // 1.0.5 adds the file_trace table (additive table, old code ignores it).
   // 1.0.6 adds the content_hash table (additive table, old code ignores it):
   //       per-file full-content SHA-256 for the incremental dataset fingerprint.
  static constexpr const char* kDatabaseVersion = "1.0.6";
  std::string engineVersion() const; bool setEngineVersion(const std::string& v);
  std::string dbVersion() const; bool setDbVersion(const std::string& v);
  // 0.9.4.130 match-set completeness baseline. Stores the engine version under
  // which a full-coverage verification pass last completed for this index.
  // Empty (absent) means the stored pair set may be incomplete -- fresh index,
  // or one written by 0.9.4.81-0.9.4.129 whose live pass never persisted
  // pairs -- so the next A/AB scan must run one full pass before trusting the
  // set. Separate from engineVersion(): that stamp is also written by
  // revalidateMatches() without a full pass and cannot prove completeness.
  std::string matchBaseline() const; bool setMatchBaseline(const std::string& v);
 // 0.9.4.154 (D1 crash marker): set while a scan is in flight, cleared on
 // every settled exit. Absent = clean; a surviving key forces one full
 // verification pass on the next A/AB scan.
 bool scanDirty() const; bool setScanDirty(bool v);
  std::string samplingGeneration() const; bool setSamplingGeneration(const std::string& v);
  // 0.9.4.81 B-slice resume frontier: opaque "key#done" string written at each
  // analyze slice boundary and cleared when the Sequential analyze completes.
  // An empty value (or a key mismatch) means "no resume". Ignored by A/AB.
  std::string analyzeFrontier() const; bool setAnalyzeFrontier(const std::string& v);
  // 0.9.4.86: cached dataset fingerprint, keyed by the index's file-set identity
  // (a manifest hash of path;size;modified;quickHash). A rescan of an unchanged
  // dataset reuses this instead of re-reading every file (the fingerprint is
  // telemetry-only but full-content, so it dominated large-scan wall time).
  std::string datasetFingerprintCache() const; bool setDatasetFingerprintCache(const std::string& v);
  // 0.9.4.197: generic meta key/value helpers for additive metadata. Used for
  // the forced-partial video path list (no schema bump; old readers ignore it).
  std::string metaValue(const std::string& key) const;
  bool setMetaValue(const std::string& key, const std::string& value);
 // Persistent thumbnail cache (display only): small JPEG previews keyed by
 // path, validated against size+mtime. Lets rescans show thumbs instantly
 // instead of re-decoding thousands of files through the per-tick budget.
 bool putThumb(const std::string& path,std::int64_t modified,std::uint64_t size,const std::vector<unsigned char>& jpeg);
 bool getThumb(const std::string& path,std::int64_t modified,std::uint64_t size,std::vector<unsigned char>& jpeg) const;
 bool pruneThumbs(); // drop rows whose file left the index
private:
    std::string path_;
    void* db_=nullptr;
    // 0.9.4.151: tracks whether this handle currently holds an open
    // transaction (set by begin/commit/rollback). saveMatches() uses it to
    // pick a SAVEPOINT when a caller transaction is already open (scan
    // checkpoints run inside the scan's transaction; a nested BEGIN would
    // fail and silently drop the match durability the comments promise).
    bool txActive_=false;
    void* upsertStmt_=nullptr;
    void* removeStmt_=nullptr;
    void* containsStmt_=nullptr;
    bool exec(const char* sql) const;
    bool saveMatchesCore(const std::vector<StoredMatch>& matches);
    bool prepareStatements();
    void finalizeStatements();
    bool forgetRows(const std::vector<std::string>& paths);
};
}

