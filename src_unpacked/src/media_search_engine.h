#pragma once
#include "scanner.h"
#include "database.h"
#include "scan_pipeline.h"
#include "analyze_mode.h"
#include "resource_policy.h"
#include "scheduler.h"
#include "profile.h"
#include "calibration.h"
#include "video_fingerprint.h"
#include "gpu_backend.h"
#include "index_manager.h"
#include "candidate_index.h"
#include "benchmark.h"
#include <atomic>
#include <mutex>
#include <string>
#include <functional>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <cstddef>
#include <cstdint>
namespace msf {
struct SearchMatch { std::string leftPath,rightPath; double percent=0;
  // 0.9.4.106: size + quick hash equal (byte-identical copies). Display-only
  // flag; it never changes the verdict or the stored percent.
  bool contentIdentical=false; };
// Compact result reference for large-result consumers. It avoids duplicating file-path
// strings for every match; indices refer to MediaSearchEngine::files() for the scan.
struct SearchMatchRef { std::size_t leftIndex=0, rightIndex=0; double percent=0; };
struct SearchReport { std::size_t scanned=0, added=0, modified=0, unchanged=0, removed=0, analyzed=0, candidates=0, groups=0, gpuImages=0, gpuFallbackImages=0;
  // Files whose decode/analysis was attempted this scan and produced no
  // fingerprint. Every scanned file ends in exactly one of
  // added / modified / unchanged / failed, and analyzed counts only the
  // successful subset of added+modified. A failed file is persisted with an
  // explicit analysis-failed flag so the next scan converges instead of
  // repeating `modified` forever, and it never enters search (fingerprint 0).
  std::size_t failed=0;
  // Per-kind user-facing summary. scanned/analyzed split by media kind so the
  // GUI can show Images and Videos rows without re-deriving them. pairs counts
  // verified matches (>= threshold) per kind; groups counts distinct linkage
  // clusters per kind; dupFiles counts files participating in any pair per
  // kind. A cluster never spans kinds (image and video indexes are separate),
  // so the per-kind groups partition the total cluster count.
  std::size_t imgScanned=0, imgAnalyzed=0, vidScanned=0, vidAnalyzed=0;
  std::size_t imgPairs=0, vidPairs=0;
  std::size_t imgGroups=0, vidGroups=0;
  std::size_t imgDupFiles=0, vidDupFiles=0;
  double candidateReductionPercent=0; std::vector<SearchMatch> matches; bool completed=true; std::size_t indexedVideos=0, videoCandidatePairs=0, videoTemporalChecks=0, videoMatches=0;
  // 0.9.4.201: files that remain in the analysis-failed state after this scan,
  // split by kind. Populated whether or not detailed-log telemetry is enabled
  // so the GUI can recommend broken-file recovery without depending on logs.
  std::vector<std::string> failedImagePaths, failedVideoPaths; };
struct ScanControl {
 std::atomic_bool cancel{false};
 std::atomic_bool pause{false};
  std::function<void(std::size_t,std::size_t,const std::string&)> progress;
   // Directory-walk producer progress (in-scope media admitted to the bounded
   // queue after quick-hash). Independent of consumer analysis so a slow image
   // batch cannot freeze the visible read counter while the walker still reads.
   std::function<void(std::size_t)> listing;
   // Consumer-side scanned count, kept distinct for engine clients/tests that
   // use walked admission to drive cancellation or batch semantics.
   std::function<void(std::size_t)> walked;
   // Producer-side read/admission count, in-scope only. Unlike walked it can
   // run ahead by at most the bounded queue capacity while analysis is busy.
   std::function<void(std::size_t)> readProgress;
  // Fingerprint-phase progress (files hashed so far, bytes hashed so far,
  // current path). The fingerprint reads every file fully and can run minutes
  // on huge datasets with no other progress signal; without this the UI sits
  // at 0% with only disk I/O visible. Fired per hashed file; the UI throttles.
  std::function<void(std::size_t,std::uint64_t,const std::string&)> fingerprintProgress;
  // 0.9.4.85: engine-version revalidation progress (pairs checked, total pairs).
  // Revalidation re-verifies every stored pair and decodes images for the
  // grey-zone ones, so it can run for minutes after an engine-version bump with
  // no other signal. Without this the UI sits at 0 with only disk I/O visible.
  std::function<void(std::size_t,std::size_t)> revalidateProgress;
  // Optional streaming delivery for large result sets. When retainMatches is false,
  // SearchReport does not materialize the full match list in memory.
  std::function<void(const SearchMatch&)> onMatch;
  // 0.9.4.143: a file whose stat/content identity changed (or that is new) and
  // was re-analyzed. The worker prunes the stored pairs touching these paths
  // before persisting, so a pair whose content no longer matches cannot
  // survive a scan (field: replaced same-name image kept the old group).
  std::function<void(const std::string&)> onChangedFile;
  // 0.9.4.81 B-slice: invoked on the worker thread at each analyze slice
  // boundary, before the engine advances the resume frontier. Lets the worker
  // persist the accumulated match set so a crash loses at most one slice.
  // Never set by non-GUI callers (benchmarks/CLI leave it empty).
  std::function<void()> analyzeCheckpoint;
 // Preferred low-allocation callback for large result sets / virtualized GUI models.
 std::function<void(const SearchMatchRef&)> onMatchRef;
  bool retainMatches=true;
  // 0 means unlimited when retainMatches is true. A positive value bounds the
  // report-owned match vector while onMatch can still receive every match.
  std::size_t maxRetainedMatches=0;
  // Paths excluded from analysis and results (e.g. GUI ignore list).
  // Compared against the canonical UTF-8 paths produced by the scanner.
  std::unordered_set<std::string> ignoredPaths;
  // 0.9.4.134 fast-rescan ("빠른 재스캔"): when true, a file whose stored row
  // matches on (size, mtime) is trusted as unchanged WITHOUT reading its
  // 64 KiB quick hash. The walk stops opening every unchanged file (the main
  // I/O and antivirus cost of a no-change rescan). Trade-off, accepted by the
  // setting: a content change that preserves both size and mtime is not
  // detected; "강제 재검증" (duplicate members) and strict mode cover that.
  bool fastRescan = false;
  // 0.9.4.154 (D1 crash marker): set by the worker from the PRE-EXISTING
  // scan_dirty state (a leftover means the previous run died mid-scan).
  // Forces one B-equivalent full verification pass regardless of the
  // match baseline. Default false: direct engine callers keep baseline-only logic.
  bool forceFullPass = false;
  // Kind selection: set false to skip images or videos entirely (GUI option).
  bool scanImages=true, scanVideos=true;
  // 0.9.4.201: broken-file recovery scan. Re-attempts settled analysis_failed
  // rows: videos accept truthful partial fingerprints up to the playable part
  // (same semantics as MSF_VIDEO_FORCE_INCOMPLETE=1) and images get a tolerant
  // FFmpeg decode fallback after WIC/PGM. Default false leaves strict scans
  // and all verdicts unchanged.
  bool recoverBroken=false;
  // 0.9.4.81: how/when candidate-pair verification runs. Default Sequential (B).
  // The verdict is identical across modes. Logged at scan start as
  // scanAnalyzeMode=<B|A|AB>.
  AnalyzeMode analyzeMode=AnalyzeMode::Sequential;
  bool telemetryEnabled=true;
  // Instrumentation purpose attached to this scan's telemetry. GUI scanners
  // leave the UserDiagnostic default; the CLI benchmark sets Benchmark.
  TelemetryPurpose telemetryPurpose=TelemetryPurpose::UserDiagnostic;
  // Walker-queue capacity override for tests (0 = production default).
  // Lets regression tests force the bounded path with small file sets.
  std::size_t walkerQueueCapacity=0;
  double revalidateMs=0;
  std::string buildVersion;
};
class MediaSearchEngine {
public:
  // Match-verdict generation, independent of the 0.9.2.x build numbers.
  // "M.m.p": patch = threshold/weight/gate tuning; minor = new stage or rule;
  // major = verdict architecture change. Any bump revalidates stored pairs on
  // the next scan (no rescan). Stored in the index DB (meta.engine_version).
   static constexpr const char* kEngineVersion = "1.5.2";
   static constexpr const char* kSamplingGeneration = "3";
  bool openIndex(const std::string& dbPath);
  bool openIndexForRoot(const std::string& rootPath, const std::string& applicationDirectory);
 // Persist the current duplicate-pair set so a later session can reload it.
 // Rows are replaced wholesale, but callers always save the full accumulation
 // (previously stored plus newly found), so pairs for files currently missing
 // from disk are preserved for resuming unfinished work. Safe on cancel: the
 // caller may pass a partial set to keep the last completed progress.
  bool saveMatches(const std::vector<SearchMatch>& matches);
  // 0.9.4.152 (P1): drop the match-completeness baseline so the next A/AB
  // scan runs one full verification pass. Used when the final match persist
  // fails: file rows are already committed with new fingerprints while the
  // pair set keeps the old rows, and only a full pass can re-derive the
  // correct set. Deleting the stamp is data-safe (it forces verification,
  // never deletes pairs).
  void invalidateMatchBaseline() { db_.setMatchBaseline(""); }
  // 0.9.4.154 (D1 crash marker): the worker records the pre-existing marker
  // state into ScanControl::forceFullPass and (re)sets the key for crash
  // coverage; the settled-exit guard clears it. Direct engine callers keep
  // baseline-only semantics (forceFullPass defaults to false).
  bool scanDirty() const { return db_.scanDirty(); }
  bool setScanDirty(bool v) { return db_.setScanDirty(v); }
 // Load the pairs persisted by the last completed scan. Paths use the same
 // canonical UTF-8 form as scan results, so reload maps 1:1 onto files().
  std::vector<SearchMatch> loadMatches() const;
 // 0.9.4.116: drop rows for match endpoints that no longer exist on disk,
 // before the stored list is shown (Load and scan quick-load). A no-op when
 // the root is not a directory, so an offline drive's index is never wiped.
 // Returns the number of forgotten paths.
 std::size_t cleanupMissingOnDisk(const std::string& root);
  // 0.9.4.93: the stored index rows (one per indexed file). The load-only path
  // ("불러오기" / Load) uses this to populate the GUI list and previews from the
  // index without walking or analyzing anything.
  std::vector<FileState> storedFiles() const { return db_.all(); }
 // Re-verify stored pairs against the current verdict logic without a full
 // rescan (no directory walk, no re-analysis). Images re-run bestMatch plus
 // the SSIM gate on DB fingerprints (grey-zone decodes only); videos re-run
 // the full pipeline verdict through the shared cache-backed temporal engine
 // (cache hits skip re-decode). Pairs whose files changed on disk or left the
 // index are kept, never dropped (union semantics for unfinished work). Drops
 // only pairs both files verify against at the scan-time line. Stamps the
 // current engine version unless cancelled (returns false, nothing stamped).
 // Pair-bounded and one-time per engine bump; cancel-aware. Counters may be null.
  bool revalidateMatches(ScanControl* control=nullptr, int* kept=nullptr, int* dropped=nullptr);
  // 0.9.4.134: forced re-verification of stored-duplicate members ("재검증").
  // No walk: reads the 64 KiB quick hash of every distinct path in the stored
  // pair set and compares it with the stored value -- this catches content
  // changes that preserved size+mtime (the fast-rescan blind spot). Changed
  // members are re-analyzed (images batched, videos single-file) and their
  // pairs are re-verified by the same targeted pipeline pass A/AB uses;
  // untouched stored pairs keep their verdict. Rows, pairs and the match set
  // are written in ONE transaction, so a cancel rolls everything back.
  // Images are verified at the product default distance 8 (GUI scans).
  struct ReverifyStats {
    std::size_t members = 0;     // distinct paths in the stored pair set
    std::size_t checked = 0;     // members whose stats + hash were read
    std::size_t changed = 0;     // members that no longer match their stored row
    std::size_t reanalyzed = 0;  // changed members re-fingerprinted
    std::size_t pairsBefore = 0;
    std::size_t pairsAfter = 0;
  };
  bool reverifyStoredDuplicates(ScanControl* control=nullptr, ReverifyStats* stats=nullptr);
  // Releases the index database so its files can be moved or removed.
  // Required on Windows, where open files cannot be deleted.
  void close();
 void setResourcePolicy(const ResourcePolicy& policy){ policy_=policy; }
 // 0.9.4.156 (V workstream): video comparison policy (GUI Video tab).
 // Set once per scan by the worker; forwarded to the fingerprint engine.
 // Effective sampling generation derives from it (see scan()).
 void setVideoPolicy(const VideoPolicy& p){ videoPolicy_=p; videoEngine_.setVideoPolicy(p); }
 const VideoPolicy& videoPolicy() const { return videoPolicy_; }
 void setExpensiveStageGuard(std::function<bool()> guard){ expensiveStageGuard_=std::move(guard); }
 ResourcePolicy resourcePolicy() const { return policy_; }
 SearchReport scan(const std::string& root, unsigned maxDistance=8, ScanControl* control=nullptr);
 bool upsertFingerprint(const std::string& path, std::uint64_t fingerprint, int kind, std::uint64_t size = 0, std::int64_t modified = 0, std::uint64_t mirrorFingerprint = 0, std::uint64_t crop4x3 = 0, std::uint64_t crop1x1 = 0, std::uint64_t crop9x16 = 0, std::uint64_t mirrorCrop4x3 = 0, std::uint64_t mirrorCrop1x1 = 0, std::uint64_t mirrorCrop9x16 = 0);
 bool removePath(const std::string& path);
 void rebuildCandidateIndexes();
 std::vector<SearchMatch> compareFingerprint(std::uint64_t fingerprint, int kind, double thresholdPercent, const std::string& excludePath = {}, std::uint64_t mirrorFingerprint = 0, std::uint64_t crop4x3 = 0, std::uint64_t crop1x1 = 0, std::uint64_t crop9x16 = 0, std::uint64_t mirrorCrop4x3 = 0, std::uint64_t mirrorCrop1x1 = 0, std::uint64_t mirrorCrop9x16 = 0) const;
const std::vector<MediaFile>& files() const { return files_; }
  // Live GPU-accelerated image counter. Images hashed on the CUDA backend
  // increment this during scan(); the GUI reads it for the status bar instead
  // of polling nvidia-smi, whose polling window cannot see sub-millisecond
  // batches. Reset to 0 at the start of every scan().
  std::uint64_t gpuImagesProcessed() const { return gpuImagesProcessed_.load(); }
  std::uint64_t analyzedCount() const { return analyzedCount_.load(); }
  // P4: files validly indexed without analysis this run (unchanged reuse).
  // Index Complete = analyzed + unchanged; the GUI label shows that sum.
  std::uint64_t unchangedCount() const { return unchangedCount_.load(); }
  bool gpuActive() const { return gpuActive_.load(std::memory_order_relaxed); }
  bool hasTelemetry() const { return telemetry_.hasData(); }
  std::string telemetryJson() const { return telemetry_.toJson(); }
  // 0.9.4.180 (P2 profiling): compact stage summary for headless CLI output.
  std::string stageSummary() const { return telemetry_.stageSummary(); }
  // 0.9.4.170 (F-2): live hardware-decode counters for the GUI status bar.
  // Incremented exactly where the per-file video stats are harvested, so
  // the label and the telemetry agree by construction. Reset at scan start.
  std::uint64_t hwFilesDecoded() const { return hwFiles_.load(); }
  std::uint64_t hwFallbacks() const { return hwFallbacks_.load(); }
  bool hwAvailable() const { return VideoDecoder::probeHwDevice(); }
  std::string hwBackend() const { std::lock_guard<std::mutex> lk(hwMutex_); return hwBackend_; }
  std::string hwCodecs() const { std::lock_guard<std::mutex> lk(hwMutex_); return hwCodecs_; }
  // 0.9.4.131: GUI worker hook -- replace the record's match counters with the
  // displayed result set (stored quick-load + this scan's emissions) before
  // telemetryJson() is read, so the detailed log agrees with the visible list.
  // CLI scans never call it, so their journal keeps describing the scan's own
  // computation (scan-scoped pairs), unchanged since 0.9.4.126.
  void applyDisplayedResultStats(std::size_t pairs, std::size_t groups,
                                 std::size_t imgPairs, std::size_t imgGroups, std::size_t imgDupFiles,
                                 std::size_t vidPairs, std::size_t vidGroups, std::size_t vidDupFiles) {
    telemetry_.setDisplayedResultStats(pairs, groups, imgPairs, imgGroups, imgDupFiles,
                                       vidPairs, vidGroups, vidDupFiles);
  }
  // B1: last scheduler decision for this engine (valid after scan()).
  SchedulerDecision lastSchedulerDecision() const { return scheduler_.lastDecision(); }
  bool hasSchedulerDecision() const { return scheduler_.hasDecision(); }
  void beginTelemetry(const TelemetryConfig& cfg, bool withSampler);
  void abortTelemetry() { telemetry_.abortUnfinished(); }
  // D8a: the dataset identity recorded by the last scan. Lets a caller (and
  // a test) confirm which input bytes produced the telemetry it is reading.
  const DatasetFingerprint& lastTelemetryDataset() const { return telemetry_.datasetFingerprint(); }
  bool getColorThumb(const std::string& path, int& w, int& h, std::vector<unsigned char>& bgra) const;
  bool getVideoThumb(const std::string& path, std::vector<unsigned char>& gray48) const;
  private:
  Database db_; std::vector<MediaFile> files_; ResourcePolicy policy_{}; VideoPolicy videoPolicy_; VideoFingerprintEngine videoEngine_; std::function<bool()> expensiveStageGuard_; IndexPaths managedIndex_{}; bool managedIndexActive_=false;
  mutable GpuBackend videoGpu_;
  std::atomic<std::uint64_t> gpuImagesProcessed_{0};
  // Live analyzed count for the GUI panel during a running scan. Incremented
  // exactly where r.analyzed increments, so the live value and the final
  // report agree by construction. Read-only atomic; no scan logic depends on it.
  std::atomic<std::uint64_t> analyzedCount_{0};
  // Live unchanged-reuse count (P4): incremented exactly where nUnchanged
  // increments. Index Complete = analyzed + unchanged.
  std::atomic<std::uint64_t> unchangedCount_{0};
  mutable std::atomic<bool> gpuActive_{false};
  TelemetryRecorder telemetry_;
  // 0.9.4.170 (F-2): HW decode accounting (see accessors above).
  std::atomic<std::uint64_t> hwFiles_{0}, hwFallbacks_{0};
  mutable std::mutex hwMutex_;
  std::string hwBackend_;   // first non-empty backend name seen this scan
  std::string hwCodecs_;    // comma-joined codec names confirmed on HW
  // B1 Minimal Adaptive Allocation: decided per scan, re-evaluated at
  // existing phase points. Gates backend use; never touches workers/queues.
  // B2: image-path recent-throughput windows feed observed rates in.
  // C3: consecutive-deviation trigger for opportunistic recalibration.
  CpuGpuScheduler scheduler_;
  ThroughputWindow schedCpuWin_, schedGpuWin_;
  DeviationTracker recalTracker_;
  struct ColorThumb { int w=0, h=0; std::vector<unsigned char> bgra; };
  static constexpr std::size_t kColorThumbMax = 2048;
  mutable std::mutex thumbMutex_;
  mutable std::list<std::pair<std::string,ColorThumb>> thumbList_;
  mutable std::unordered_map<std::string,std::list<std::pair<std::string,ColorThumb>>::iterator> thumbMap_;
  void putColorThumb(const std::string& path, int w, int h, std::vector<unsigned char>&& bgra) const;
 std::vector<FileState> candidateStates_;
 CandidateIndex imageCandidates_;
 CandidateIndex videoCandidates_;
 CandidateIndex videoCrop4x3_, videoCrop1x1_, videoCrop9x16_;
 CandidateIndex imageCrop4x3_, imageCrop1x1_, imageCrop9x16_;
};
}

