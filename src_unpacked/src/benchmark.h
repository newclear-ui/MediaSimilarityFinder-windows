#pragma once
#include "analyze_telemetry.h"
#include "dataset_fingerprint.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
namespace msf {
// Node A (0.9.4 development line): TelemetryRecorder is the shared runtime
// instrumentation layer for the Adaptive Scheduler and video-decode work,
// not just a result display. Callers declare their purpose explicitly:
// UserDiagnostic (GUI real-search diagnostics) or Benchmark (CLI controlled
// comparison). A measured zero and "never measured" must never share one
// representation.
enum class MeasureState { NotMeasured, Measured, NotAvailable, Partial, Failed, Fallback };
inline const char* measureStateName(MeasureState s) {
  switch (s) {
    case MeasureState::Measured: return "measured";
    case MeasureState::NotAvailable: return "not_available";
    case MeasureState::Partial: return "partial";
    case MeasureState::Failed: return "failed";
    case MeasureState::Fallback: return "fallback";
    default: return "not_measured";
  }
}
enum class TelemetryPurpose { UserDiagnostic, Benchmark };
inline const char* telemetryPurposeName(TelemetryPurpose p) { return p == TelemetryPurpose::Benchmark ? "Benchmark" : "UserDiagnostic"; }
struct TelemetryConfig {
  std::string root;
  std::string build;
  std::string engine;
  std::string db;
  bool detail = true;
  unsigned distance = 8;
  int cpuWorkers = 0;
  bool gpuEnabled = true;
  // Canonical GPU backend name as resolved by the GPU abstraction
  // ("CUDA", "CPU", ...). Empty = not recorded (pre-Node-A caller).
  std::string gpuBackend;
  std::size_t gpuBatch = 256;
  bool scanImages = true;
  bool scanVideos = true;
  bool cudaAvailable = false;
  // 0.9.4.134: fast-rescan provenance ("빠른 재스캔" setting). Recorded so a
  // detailed log states whether the walk trusted (size,mtime) or compared the
  // 64 KiB quick hash. Additive config key; old readers ignore it.
  bool fastRescan = false;
  TelemetryPurpose purpose = TelemetryPurpose::UserDiagnostic;
};
struct SlowFile {
  std::string path;
  double ms = 0;
  std::uint64_t bytes = 0;
  double durationSec = 0;
  std::size_t frames = 0;
};
// 0.9.4.144: files whose analysis failed, with the reason, for the detailed
// log (same presentation slot as the slowest lists).
struct FailedFile {
  std::string path;
  std::string reason;
  double ms = 0;
};
struct ResourceSample {
    double tMs = 0;
    // Absolute wall-clock anchor in the same localTimeStr() convention as
    // meta.startedAt/finishedAt. tMs stays the relative axis; wallTime lets two
    // runs' timelines be compared directly. Second resolution by convention.
    std::string wallTime;
    double cpuProc = 0;
    double cpuSys = 0;
    double memMB = 0;
    bool gpu = false;
    double ioReadBps = 0;
    double ioWriteBps = 0;
    };
// 0.9.4.133: system-wide busy percent from GetSystemTimes deltas. Windows
// kernel time INCLUDES idle time, so the busy fraction is
// (kernel + user - idle) / (kernel + user). Returns 0 when the interval is
// empty and clamps an inconsistent idle delta. Header-inline so the formula
// carries a unit test (benchmark_test) instead of living untested inside the
// sampler, where the old idle-in-denominator bug read ~50% on an idle machine.
inline double systemBusyPercent(unsigned long long dIdle, unsigned long long dKernel,
                                unsigned long long dUser) {
    const unsigned long long tot = dKernel + dUser;
    if (tot == 0) return 0.0;
    const unsigned long long idle = dIdle > tot ? tot : dIdle;
    return 100.0 * (double)(tot - idle) / (double)tot;
}
// Node A: scheduler-decision record. Structure only ??the Node B Adaptive
// Scheduler fills it; until then it stays NotMeasured and must not be read
// as "zero work share".
struct SchedulerTelemetry {
  MeasureState state = MeasureState::NotMeasured;
  double initialCpuCapacity = 0, initialGpuCapacity = 0;
  double currentCpuCapacity = 0, currentGpuCapacity = 0;
  double cpuWorkShare = 0, gpuWorkShare = 0;
  double cpuQueueDepth = 0, gpuQueueDepth = 0;
  double cpuQueueWaitMs = 0, gpuQueueWaitMs = 0;
  std::uint64_t adjustmentCount = 0, throttlingEvents = 0, externalLoadThrottling = 0;
  std::string selectedBackend;
  std::uint64_t backendFallbacks = 0;
  void markMeasured() { state = MeasureState::Measured; }
  std::string toJson() const;
};
// Node A: calibration record. Structure only ??Node C implements calibration.
struct CalibrationTelemetry {
  MeasureState state = MeasureState::NotMeasured;
  bool started = false, completed = false;
  double durationMs = 0, confidence = 0;
  double cpuThroughput = 0, gpuThroughput = 0;
  double resizeThroughput = 0, decodeThroughput = 0;
  double transferCostMs = 0, queueLatencyMs = 0;
  // C2: per-metric states. Unmeasured values are never bare zeros anymore
  // (schema v2); readers must check states, not magnitudes.
  MeasureState cpuState = MeasureState::NotMeasured;
  MeasureState gpuState = MeasureState::NotMeasured;
  MeasureState resizeState = MeasureState::NotMeasured;
  MeasureState decodeState = MeasureState::NotMeasured;
  MeasureState transferState = MeasureState::NotMeasured;
  MeasureState queueState = MeasureState::NotMeasured;
  std::string profileId, profileVersion;
  void markMeasured() { state = MeasureState::Measured; }
  std::string toJson() const;
};
class TelemetryRecorder {
public:
  ~TelemetryRecorder();
  static constexpr std::size_t kSlowTop = 20;
  static constexpr std::size_t kFailedTop = 50;
  static constexpr int kSampleMs = 250;
  static constexpr std::size_t kMaxSamples = 50000;
  // Independent of app/engine/db versions; bump only on telemetry JSON
  // document change. NOTE: this number versions the telemetry document's
  // compatibility, not the CLI benchmark workflow; "benchmark" in the name
  // is legacy schema identity and is kept so existing readers keep working.
  // v2: calibration metric states (C2 first fills CalibrationTelemetry).
  // v3: D1a image-batch observability keys (packMs, cpuHashMs, batchCount,
  // batchItems, batchMaxDepth, batchState).
  // v4: D1b walker-queue and video-range keys.
  // v5: D2 per-range slowest-file key (maxRangeFileMs).
  // v6: D3-Minimal walker capacity + blocked ticks.
  // v7: D4a backend-internal GPU timing split (h2d/kernel/d2h device ms,
  //     host sync wait, host total) with per-metric states.
  // v8: D8a dataset identity (fingerprint + version + counts + state) so
  //     repeated runs can prove they used the same input data.
  //   v9: D9a analyze internal stage split (index/scan/verify/video) plus
  //     verify cache/SSIM counters and their derived rates.
  // 0.9.4.81 adds analyze.mode (B/A/AB). Additive key only: the version stays 9
  // (the schema is additive by construction; see benchmark_schema_test).
  static constexpr int kBenchmarkSchemaVersion = 9;
  // Sentinel for "frame count not provided by this caller".
  static constexpr std::size_t kFramesNotProvided = (std::numeric_limits<std::size_t>::max)();
  void start(const TelemetryConfig& cfg);
  void reset();
  // D8a: attaches dataset identity. Called by the engine right after start()
  // so every run carries proof of which input data produced it. A
  // non-"measured" result records state + null fingerprint, never a zero.
  void setDatasetFingerprint(const DatasetFingerprint& fp);
  const DatasetFingerprint& datasetFingerprint() const { return datasetFp_; }
  bool sampling() const { return sampling_.load(std::memory_order_relaxed); }
  bool finished() const { return finished_; }
  void addImageStageMs(double ms);
  void addVideoStageMs(double ms);
  void addAnalyzeMs(double ms);
  // D9a: analyze internal stage split + verify counters. The engine copies
  // the sink filled by ScanPipeline; the recorder only renders it, so
  // verification code never depends on engine telemetry. A stage that never
  // ran is reported not_measured, never 0.
  void setAnalyzeTelemetry(const AnalyzeTelemetry& t);
  // 0.9.4.81: analyze mode key (B/A/AB) for this run, rendered in the analyze
  // object so a detailed-log reader can attribute the run to its mode.
  void setAnalyzeModeKey(const std::string& key) { analyzeModeKey_ = key; }
  void addWalkMs(double ms);
  void addRevalidateMs(double ms);
  // Node A global stages (additive; unrecorded stages stay NotMeasured).
  void addIncrementalMs(double ms);
  void addCandidateIndexMs(double ms);
  void addSimilarityMs(double ms);
  void addPersistenceMs(double ms);
  void addImage(std::uint64_t bytes, double decodeMs, double hashMs, double cropMs, bool usedGpu, const std::string& path);
  void addGpuBatchMs(double ms);
  // Node D1a image batch boundary observability.
  void beginImageBatch(std::size_t items);
  void endImageBatch();
  void addImagePackMs(double ms);
  void addImageCpuHashMs(double ms);
  // Node A image GPU sub-stages (structure only until queue/transfer split lands).
  void addImageGpuQueueMs(double ms);
  void addImageTransferMs(double ms);
  void addImageExecMs(double ms);
  // D4a: backend-internal timing for one GPU hash batch. The device-side
  // values come from timing points inside the GPU backend; syncMs and
  // totalMs are host wall time. Never call with partial data: either the
  // backend measured the whole call or the recorder is left untouched so the
  // metrics stay not_measured (never a zero standing in for missing time).
  void addImageGpuDeviceTiming(double h2dDeviceMs, double kernelDeviceMs,
                               double d2hDeviceMs, double syncHostMs,
                               double hostTotalMs, bool usedGpu);
  // Node D1b: walker-queue and video-range observability. Depth values are
  // passed in by the engine (exact queue.size() under its lock); the
  // recorder only accumulates counts and the maximum.
  void recordWalkerEnqueue(std::size_t depthAfterPush);
  void recordWalkerDequeue(std::size_t depthAfterPop);
  void noteWalkerStarved();
  // 0.9.4.78 watchdog snapshot readers (additive; existing recording untouched).
  std::uint64_t walkBlockedTicks() const { return walkBlocked_.load(std::memory_order_relaxed); }
  std::uint64_t walkStarvedTicks() const { return walkStarved_.load(std::memory_order_relaxed); }
  // D3-Minimal: capacity is config (like sampleMs), blockedTicks counts
  // producer waits entered while full (100 ms units, roughly).
  void setWalkerCapacity(std::size_t capacity);
  void noteWalkerBlocked();
  // D1b range count/files; D2 adds the slowest file in the range so join
  // waste (rangeWall - maxFile) is quantifiable from JSON alone.
  void recordVideoRange(std::size_t files, double maxFileMs);
  void addVideo(std::uint64_t bytes, double durationSec, double buildMs, std::size_t frames, const std::string& path,
                std::size_t decodedFrames = kFramesNotProvided, std::size_t sampledFrames = kFramesNotProvided,
                bool cacheHit = false);
  void addVideoGpu(bool used, bool fallback, double gpuMs);
  // 0.9.4.161 (P1): per-file decode-stage split (decode sweep wall time vs
  // CPU pHash compute time). Additive; cache hits contribute measured 0.
  void addVideoStages(double decodeMs, double phashCpuMs);
  // 0.9.4.177 (P0): measured decode-stage sub-split inside decodeMs
  // (D3D11VA/D3D12VA hwframe download vs CPU sws grayscale conversion).
  // Additive; unscanned corpora report null/not_measured.
  void addVideoStageSplit(double hwDownloadMs, double swsMs);
  // 0.9.4.180 (P2 profiling): additive per-file build-stage split. Every
  // field is measured inside VideoFingerprintEngine::build(); cache hits
  // contribute 0 to stages that did not run, and cacheLoadMs measures the
  // lookup itself. Uncalled runs stay null/not_measured.
  void addVideoProfile(double openMs, double derive32Ms, double fingerprintMs,
                       double selectMs, double phashWallMs, double cropMs,
                       double cacheLoadMs, double cacheSaveMs);
  // Main-thread DB upsert+settlement cost per video result (outside the
  // worker build call). Additive; only called when a video result settles.
  void addVideoPersistMs(double ms);
  // 0.9.4.164 (P2): per-file decode anomaly count (rejected packets,
  // non-EOF demuxer read errors). Additive; a cache hit contributes a
  // measured 0, exactly like decodedFrames.
  void addVideoDecodeErrors(std::uint64_t errors);
  // 0.9.4.166 (P1): NOPTS fallback count (assumed-timing samples).
  // Additive; a cache hit contributes a measured 0, like decodeErrors.
  void addVideoNopts(std::uint64_t n);
  // 0.9.4.170 (F-2): per-file hardware decode usage. files = builds with >=1
  // HW frame; fallbacks = pre-emit HW failures recovered in software.
  // Additive; a cache hit contributes measured 0 (no decode ran at all).
  void addVideoHw(bool used, std::uint64_t fallbacks);
// E-3B: records one planner decision for one video file. Called for every
// analysed file, including cache hits, because the decision is cheap input
// analysis and is exactly what a reader needs to see when a scan looks odd.
void addVideoPlan(int decision, int reason, bool sparseAccepted, bool sparseRejected,
                  long long sparseSeeks, long long sparseDecoded, long long landingViolations);
  void addStreamedMatch() { streamedMatches_.fetch_add(1, std::memory_order_relaxed); }
  // 0.9.4.144: record an analysis failure (reason + path) for the detailed log.
  void addFailedFile(bool video, const std::string& path, std::string reason, double ms);
  // 0.9.4.197: list of files recovered as forced partial fingerprints
  // (successful analysis under MSF_VIDEO_FORCE_INCOMPLETE=1). Rendered in the
  // detailed-log report and saved JSON so the user can review them.
  void setForcedPartialFiles(const std::vector<std::string>& paths);
  void startSampler(std::function<bool()> gpuActive);
  void stopSampler();
  void abortUnfinished();
  // Node A cancellation / partial execution (additive; completed flag kept).
  void setCancelled(const std::string& reason);
  void setPaused(bool paused);
  void setFailed(const std::string& stage, const std::string& reason);
  void setCompletionReason(const std::string& reason);
  void setFileProgress(std::size_t started, std::size_t completed, std::size_t remaining);
  // Per-kind user-facing summary. Set alongside finalize() from the engine's
  // per-kind counters. Zero by default; serialized with measured/not_measured
  // states like every other optional telemetry value.
  void setKindScanned(std::size_t imgScanned, std::size_t vidScanned);
  void setMatchBreakdown(std::size_t imgPairs, std::size_t imgGroups, std::size_t imgDupFiles,
                         std::size_t vidPairs, std::size_t vidGroups, std::size_t vidDupFiles);
  // 0.9.4.131: displayed result-set override (GUI worker path only). The GUI
  // streams the stored match set (quick-load) plus this scan's emissions, so
  // the record's match counters must describe that displayed set -- otherwise
  // an all-unchanged rescan logs "pairs 0, groups 0" while the list shows
  // thousands. Values set here replace the serialized pairs/groups and the
  // per-kind fields; candidates and reductionPct stay scan-scoped work
  // metrics. CLI scans never call this, so their journal keeps describing the
  // scan's own computation.
  void setDisplayedResultStats(std::size_t pairs, std::size_t groups,
                               std::size_t imgPairs, std::size_t imgGroups, std::size_t imgDupFiles,
                               std::size_t vidPairs, std::size_t vidGroups, std::size_t vidDupFiles);
  // Scan-phase API for cancellation diagnosis. Call at each phase entry;
  // the value is only surfaced as meta.cancelledDuring when cancelled.
  void setPhase(const std::string& phase) { phase_ = phase; }
  SchedulerTelemetry& scheduler() { return scheduler_; }
  const SchedulerTelemetry& scheduler() const { return scheduler_; }
  CalibrationTelemetry& calibration() { return calibration_; }
  const CalibrationTelemetry& calibration() const { return calibration_; }
  void finalize(bool completed, std::size_t scanned, std::size_t analyzed, std::size_t unchanged,
                std::size_t candidates, std::size_t matches, std::size_t groups, double reductionPct,
                std::uint64_t gpuImages, std::uint64_t gpuFallback);
  std::string toJson() const;
  // 0.9.4.180 (P2 profiling): compact single-line stage summary for headless
  // scan / validation output. Uses the same measured values and states as
  // toJson(); unmeasured values print as null rather than a zero.
  std::string stageSummary() const;
  bool hasData() const { return started_; }
  std::uint64_t videoGpuFallbacks() const { return vidGpuFallback_.load(); }
  static std::string escapeJson(const std::string& s);
private:
  void sampleOnce(double tMs);
  bool started_ = false;
  TelemetryConfig cfg_;
  DatasetFingerprint datasetFp_{};
  AnalyzeTelemetry analyzeTel_{};
  bool analyzeTelRecorded_ = false;
    std::string startedAt_;
    // Wall-clock finish, recorded at finalize() in the same localTimeStr()
    // convention as startedAt_. Never derived from wallMs.
    std::string finishedAt_;
    // Current scan phase for cancellation diagnosis ("fingerprint", "walk",
    // "analyze"). Set at each phase entry; serialized as cancelledDuring only
    // when the run actually cancelled, else empty.
    std::string phase_;    std::string runId_;
    // 0.9.4.81: analyze mode key (B/A/AB), rendered in the analyze object.
    std::string analyzeModeKey_;
  double wallMs_ = 0;
  long long startTick_ = 0;
  double walkMs_ = 0, imageStageMs_ = 0, videoStageMs_ = 0, analyzeMs_ = 0, revalidateMs_ = 0;
  double incrementalMs_ = 0, candidateIndexMs_ = 0, similarityMs_ = 0, persistenceMs_ = 0;
  bool walkRecorded_ = false, imageStageRecorded_ = false, videoStageRecorded_ = false;
  bool analyzeRecorded_ = false, revalidateRecorded_ = false, incrementalRecorded_ = false;
  bool candidateIndexRecorded_ = false, similarityRecorded_ = false, persistenceRecorded_ = false;
  std::atomic<std::uint64_t> imgCount_{0}, imgBytes_{0}, imgGpu_{0};
  std::atomic<long long> imgDecodeNs_{0}, imgHashNs_{0}, imgCropNs_{0}, imgGpuNs_{0};
  std::atomic<long long> imgQueueWaitNs_{0}, imgTransferNs_{0}, imgExecNs_{0}, imgPackNs_{0}, imgCpuHashNs_{0};
    std::atomic<std::uint64_t> imgBatchCount_{0}, imgBatchItems_{0}, imgBatchMaxDepth_{0};
    // D4a: per-batch backend-internal timing. Kept separate per boundary so
    // the JSON can show which element dominates instead of one lumped value.
    std::atomic<long long> imgH2dNs_{0}, imgKernelNs_{0}, imgD2hNs_{0};
    std::atomic<long long> imgSyncNs_{0}, imgGpuTotalNs_{0};
    std::atomic<std::uint64_t> imgGpuTimedBatches_{0};
    bool imgH2dRecorded_ = false, imgKernelRecorded_ = false, imgD2hRecorded_ = false;
    bool imgSyncRecorded_ = false, imgGpuTotalRecorded_ = false;
  bool imgDecodeRecorded_ = false, imgHashRecorded_ = false, imgCropRecorded_ = false, imgGpuRecorded_ = false;
  bool imgQueueWaitRecorded_ = false, imgTransferRecorded_ = false, imgExecRecorded_ = false;
  std::atomic<std::uint64_t> vidCount_{0}, vidBytes_{0}, vidFrames_{0};
  std::atomic<std::uint64_t> vidDecodedFrames_{0}, vidSampledFrames_{0};
  bool vidDecodedRecorded_ = false, vidSampledRecorded_ = false;
  // D1b: async video-range granularity (ranges launched, files admitted).
  // D2: slowest file per range (join-waste accounting).
  std::atomic<std::uint64_t> vidRangeCount_{0}, vidRangeFiles_{0};
  std::atomic<long long> vidRangeMaxNs_{0};
  std::atomic<long long> vidBuildNs_{0};
  std::atomic<long long> vidDecodeNs_{0}, vidPhashCpuNs_{0};
  bool vidDecodeRecorded_ = false, vidPhashCpuRecorded_ = false;
  std::atomic<long long> vidHwDownloadNs_{0}, vidSwsNs_{0};
  bool vidStageSplitRecorded_ = false;
  // 0.9.4.180 (P2 profiling): additive video build-stage split.
  std::atomic<long long> vidOpenNs_{0}, vidDerive32Ns_{0}, vidFingerprintNs_{0};
  std::atomic<long long> vidSelectNs_{0}, vidPhashWallNs_{0}, vidCropNs_{0};
  std::atomic<long long> vidCacheLoadNs_{0}, vidCacheSaveNs_{0};
  bool vidProfileRecorded_ = false;
  std::atomic<long long> vidPersistNs_{0};
  bool vidPersistRecorded_ = false;
  std::atomic<std::uint64_t> vidDecodeErrors_{0};
  bool vidDecodeErrorsRecorded_ = false;
  std::atomic<std::uint64_t> vidNopts_{0};
  bool vidNoptsRecorded_ = false;
  // 0.9.4.170 (F-2): HW-decoded files and SW-recovered HW failures.
  std::atomic<std::uint64_t> vidHwFiles_{0}, vidHwFallbacks_{0};
  bool vidHwRecorded_ = false;
  std::atomic<std::uint64_t> vidGpu_{0}, vidGpuFallback_{0};
  std::atomic<long long> vidGpuNs_{0};
  // E-3B adaptive sampling planner. A fallback must never be silent, so the
  // decision, the reason, whether a sparse result was accepted, and why one was
  // rejected are all counted separately.
  std::atomic<std::uint64_t> vidPlanTotal_{0}, vidPlanSeq_{0}, vidPlanSparse_{0}, vidPlanUnavail_{0};
  std::atomic<std::uint64_t> vidPlanAccepted_{0}, vidPlanRejected_{0}, vidPlanLandingViol_{0};
  std::atomic<long long> vidPlanSparseSeeks_{0}, vidPlanSparseDecoded_{0};
  // Reasons are an enum today; a fixed slot per reason keeps the JSON stable
  // without inventing a dynamic key space.
  static constexpr int kPlanReasonCount = 9;
  std::atomic<std::uint64_t> vidPlanReason_[kPlanReasonCount];
  // D1b walker queue: unbounded by construction, so the producer never
  // blocks (no producerBlocked counter exists); the consumer records idle
  // polls while the walker is alive as starved ticks.
  std::atomic<std::uint64_t> walkQueued_{0}, walkDequeued_{0}, walkMaxDepth_{0};
  std::atomic<std::uint64_t> walkStarved_{0};
  std::atomic<std::uint64_t> walkCapacity_{0}, walkBlocked_{0};
  std::atomic<double> vidPlaySec_{0};
  mutable std::mutex slowMutex_;
  std::vector<SlowFile> slowImages_, slowVideos_;
  // 0.9.4.144: analysis failures (reason + path), capped at kFailedTop.
  std::vector<FailedFile> failedImages_, failedVideos_;
  // 0.9.4.197: forced partial-fingerprint video paths (already persisted in the
  // index meta by MediaSearchEngine; rendered here for the report).
  std::vector<std::string> forcedPartialVideos_;
  // 0.9.4.145: total failure count (the list above is capped).
  std::atomic<std::size_t> failedCount_{0};
  std::atomic<bool> sampling_{false};
  std::function<bool()> gpuActiveFn_;
  std::thread sampler_;
  mutable std::mutex sampleMutex_;
  std::vector<ResourceSample> samples_;
  bool samplerStarted_ = false;
  // Disk I/O of the scanned volume (PDH LogicalDisk, drive-wide) plus
  // process-attributed cumulative totals. Lets slow-file buildMs be compared
  // against drive saturation instead of guessing CPU vs I/O bound.
  void* diskQuery_ = nullptr;
  void* diskReadCounter_ = nullptr;
  void* diskWriteCounter_ = nullptr;
  std::string diskVolume_;
  bool diskAvailable_ = false;
  // Latched at open time: stopSampler() closes the query, but the samples
  // taken while it was open stay measured (never re-labeled not_available).
  bool diskWasAvailable_ = false;
  std::atomic<unsigned long long> procIoReadBytes_{0}, procIoWriteBytes_{0};
  std::atomic<unsigned long long> procIoReadOps_{0}, procIoWriteOps_{0};
  // Total physical system RAM in MiB, captured once at start(). Lets the
  // process peak (memMBMax) be judged against the machine, which is what
  // matters on low-memory systems. 0 means not captured.
  double memSystemMB_ = 0;
  void openDiskCounters();
  void closeDiskCounters();
  bool samplesTruncated_ = false;
  long long prevProcK_ = -1, prevProcU_ = -1, prevSysI_ = -1, prevSysK_ = -1, prevSysU_ = -1, prevTick_ = -1;
  int cpuCount_ = 1;
  bool completed_ = false;
  bool cancelled_ = false, paused_ = false, failed_ = false;
  std::string failedStage_, completionReason_;
  std::size_t filesStarted_ = 0, filesCompleted_ = 0, filesRemaining_ = 0;
  bool fileProgressRecorded_ = false;
  SchedulerTelemetry scheduler_;
  CalibrationTelemetry calibration_;
  bool finished_ = false;
  std::atomic<std::uint64_t> streamedMatches_{0};
  std::size_t scanned_ = 0, analyzed_ = 0, unchanged_ = 0, candidates_ = 0, matches_ = 0, groups_ = 0;
  double reductionPct_ = 0;
  std::uint64_t gpuImages_ = 0, gpuFallback_ = 0;
  std::size_t imgScanned_ = 0, vidScanned_ = 0;
  std::size_t imgPairs_ = 0, imgGroups_ = 0, imgDupFiles_ = 0;
  std::size_t vidPairs_ = 0, vidGroups_ = 0, vidDupFiles_ = 0;
  bool kindBreakdownSet_ = false;
  // 0.9.4.131: displayed result-set override (see setDisplayedResultStats).
  bool displayedSet_ = false;
  std::size_t dispPairs_ = 0, dispGroups_ = 0;
  std::size_t dispImgPairs_ = 0, dispImgGroups_ = 0, dispImgDupFiles_ = 0;
  std::size_t dispVidPairs_ = 0, dispVidGroups_ = 0, dispVidDupFiles_ = 0;
};
}




