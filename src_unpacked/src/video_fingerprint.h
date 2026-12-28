#pragma once
#include "video_decoder.h"
#include "crop_fingerprint.h"
#include "video_policy.h"
#include "temporal_anchor.h"
#include "profile.h"
#include <cstdint>
#include <string>
#include <vector>
#include <list>
#include <unordered_map>
#include <mutex>
#include <condition_variable>
#include <atomic>
namespace msf {
class GpuBackend;
// 0.9.4.171: cache-identity for the kept-selection method + structured
// sampling state (test-visible; VideoFingerprintEngine::keptPolicyId wraps
// it with the memory-cache lookup). Default policy without structured
// returns the legacy string byte-identically ("v1+seg" / "custom:…+seg",
// "+var" under MSF_VIDEO_KEPT=legacy) so default caches do not rebuild.
std::string videoKeptPolicyId(const VideoPolicy& policy);
struct VideoBuildStats {
  bool gpuUsed=false; bool gpuFallback=false; double gpuMs=0;
  // Node A: decoded vs sampled stay separate. decodedFrames = frames actually
  // decoded this run (0 on cache hit is measured, not missing), including
  // intermediate sweep frames that matched no sample and were discarded;
  // sampledFrames
  // = sample-plan intent (unknown on cache hit); keptFrames = final hashes.
  std::size_t decodedFrames=0, sampledFrames=0, keptFrames=0;
  bool cacheHit=false;
  // 0.9.4.197: true when this build accepted missing trailing targets only
  // under the explicit MSF_VIDEO_FORCE_INCOMPLETE opt-in (partial fingerprint).
  bool forcedIncomplete=false;
  // 0.9.4.161 (P1): decode-stage split. decodeMs = sweep wall time
  // (decode + grayscale convert, both planner paths); phashCpuMs = CPU
  // pHash compute time only (0 when the GPU batch covers everything).
  // Cache hit records 0 for both (measured, like decodedFrames).
  // 0.9.4.177 (P0): measured sweep stage split (ms). Cache hit records 0 like
  // the other decoder timing fields.
  double hwDownloadMs=0, swsMs=0;
  // 0.9.4.180 (P2 profiling): additive per-file stage split (ms). All are
  // measured inside the same build call; cache hits record 0 for stages that
  // did not run (measured zero, like decodedFrames) except cacheLoadMs which
  // measures the lookup that produced the hit. Non-overlapping relations:
  //   openMs + decodeMs + fingerprintMs + cacheLoadMs + cacheSaveMs <= buildMs
  //   derive32Ms <= decodeMs
  //   selectMs + phashWallMs + cropMs <= fingerprintMs
  //   gpuMs + phashCpuMs <= phashWallMs
  double openMs=0, derive32Ms=0, fingerprintMs=0, selectMs=0, phashWallMs=0, cropMs=0;
  double cacheLoadMs=0, cacheSaveMs=0;
  // 0.9.4.164 (P2): decode anomaly count (rejected packets, non-EOF
  // demuxer read errors). Cache hit records 0 (measured, like
  // decodedFrames). Sparse-path issues stay in the planner stats.
  // 0.9.4.166 (P1): noptsFrames counts NOPTS fallbacks (assumed timing).
  std::size_t decodeErrors=0, noptsFrames=0;
  double decodeMs=0, phashCpuMs=0;
  // 0.9.4.170 (F-2 re-review): hardware decode state for this build.
  // hwUsed = at least one frame arrived via HW; hwBackend names the device
  // ("d3d11va"); hwCodec names the codec that used it; hwFallbacks counts
  // pre-emit HW failures recovered in software (0 common). Software stays
  // the default: see VideoDecoder::hwFailedPreEmit/reopenSoftware.
  bool hwUsed=false; std::string hwBackend, hwCodec; int hwFallbacks=0;
  // 0.9.4.167 (V2): structure-probe summary (measurement-only, diagnostic).
  // Populated when MSF_VIDEO_STRUCTURE=1; otherwise probed stays
  // false. No telemetry aggregation yet (field observability ships with
  // the V-gate validation); unit + e2e pins cover the probe itself.
  // 0.9.4.171 (V cohort sampling): the same fields are populated when
  // MSF_VIDEO_STRUCTURE=full (structured sampling validation opt-in).
  // structWindows counts the structure segments consumed by
  // selectKeptStructured (0 on fallback to uniform segmented).
  bool structProbed=false;
  int structSegments=0;
  double structConfidence=0;
  // 0.9.4.171: cohort sampling telemetry (additive, report-only).
  // cohort = G-index 0..7 for this build; cohortStructured = the
  // structured probe plan was used (opt-in); structWindows = windows
  // consumed by the kept selection (0 = uniform fallback).
  int cohortId=0;
  bool cohortStructured=false;
  int structWindows=0;
  // 0.9.4.172 (TemporalAnchorV1, directive §4/§6): anchor-index build
  // telemetry (additive, report-only). Populated only when the anchor
  // path runs (VideoReadStrategy::TemporalAnchorV1 + MSF_VIDEO_ANCHOR=1);
  // the V3 fingerprint above is built identically either way.
  bool anchorBuilt=false;
  int anchorFrames=0;
  double anchorMs=0;
  // E-3B: sampling-planner telemetry. Reported so a decision can be explained
  // and so a fallback is never silent. strategy is a samplingDecisionName(); a
  // non-nullptr value is recorded even on a cache hit, because the decision is
  // cheap input analysis, not decoding.
  int  planDecision=0;              // msf::SamplingDecision
  int  planReason=0;                // msf::SamplingReason
  bool planSparseAccepted=false;    // sparse result was produced and used
  bool planSparseRejected=false;    // sparse was attempted and rejected
  long long planSparseSeeks=0, planSparseDecoded=0, planSparseLandingViolations=0;
};
// 0.9.4.185: result of the bounded per-type D3D11VA-vs-software decode probe
// used by AUTO video decode. No user file is written; a representative
// eligible video of each unknown type bucket is measured with 3 alternating
// HW/SW runs over a short prefix window before decode workers start.
struct VideoDecodeProbeResult {
  bool valid=false;            // a usable timed comparison exists
  bool preferHardware=false;   // HW decoded and was >= 5% faster (and parity OK)
  bool hwUsed=false;           // the HW instance actually produced HW frames
  bool parityOk=false;         // sampled HW/SW 96x96 + 32x32 frames identical
  std::string key;             // 0.9.4.185: per-type bucket key
  std::string backend;         // hardware backend tested (e.g. "d3d11va")
  int frames=0;                // sampled frames in the probe window
  int runs=0;                  // 0.9.4.185: timed runs per backend (median used)
  double hwMs=0, swMs=0;       // median open+short-sweep+close wall per backend
  double hwFps=0, swFps=0;     // decoded frames / second
  std::string reason;          // measurement or fallback reason
};
// 0.9.4.185: actual decode use in this scan for one representative type bucket.
// Cache hits are excluded (nothing was decoded); CPU/GPU decode time is
// accumulated separately so the profile can show the real per-type split.
struct VideoDecodeBucketUsage {
  long long files=0;
  long long hwFiles=0;
  long long hwFallbacks=0;
  double hwDecodeMs=0.0;
  double swDecodeMs=0.0;
};
// 0.9.4.185: small type bucket used by the adaptive decode policy. The key is
// codec family + short-side resolution band (sd/hd/uhd) + optional "_10"
// for >8-bit sources (examples: h264_hd, hevc_uhd_10, av1_hd).
std::string videoDecodeBucketKey(const VideoInfo& info);
// Probe only representative files: at least 8 s of content and a 360px short
// side. Tiny/short first files must never decide the global/per-type policy.
bool videoDecodeProbeEligible(const VideoInfo& info);
struct VideoSimilarityStats { bool gpuUsed=false; bool gpuFallback=false; double gpuMs=0; std::size_t gpuPairs=0;
  // 0.9.4.158 (P2): gpuPairs historically counted every Hamming-gated pair
  // offered to the GPU path, including sub-threshold batches (<8) that ran
  // on the CPU. Kept for telemetry continuity; the split below separates
  // offered work from work the GPU actually executed.
  // 0.9.4.164 (P2): fallback attribution. Sub-threshold batches never
  // reach the GPU; failed batches reached it and fell back.
  std::size_t gpuSubmitted=0; std::size_t gpuCompleted=0;
  std::size_t smallBatchPairs=0; std::size_t failedBatchPairs=0;
  // 0.9.4.162 (P1): CPU-fallback MSSIM time (frame_ssim when the GPU batch
  // does not run). GPU time is gpuMs; together with submitted/completed
  // they show where match-stage MSSIM actually ran.
  // 0.9.4.167 (V4): match coverage, always computed (report-only).
  // Strict gating (env) may zero the score; these describe why.
  double cpuMs=0;
  double covShort=0, covLong=0;
  std::size_t covSegments=0;
  // 0.9.4.169 (V4): covShort/covLong/covSegments now count only cells that
  // still pass the gate AFTER the SSIM blend (the same evidence the DTW
  // score uses). rawCov* keep the old Hamming-only fractions (pre-SSIM,
  // any mirror variant) so the two can be compared per pair.
  double rawCovShort=0, rawCovLong=0;
  // Scored-pair count for the AnalyzeTelemetry mean denominator.
  std::size_t scoredPairs=0;
  // 0.9.4.173 (TemporalAnchorV2, directive §6/§8): anchor comparison
  // telemetry (additive, report-only). Populated per pair when the anchor
  // path is armed and both indexes are available from memory (no decode).
  // Means are sum/count, computed by the reader.
  std::size_t anchorPairs=0;
  double anchorScoreSum=0;
  std::size_t anchorValidSum=0;
  std::size_t anchorDup=0, anchorUncertain=0, anchorDiff=0;
  int anchorStrategy=0; };
struct VideoFingerprint{double duration=0;std::vector<double> timestamps;std::vector<std::uint64_t> hashes;
 std::vector<std::uint64_t> mirrorHashes;
 std::uint64_t crop4x3=0,crop1x1=0,crop9x16=0;
 std::uint64_t mirrorCrop4x3=0,mirrorCrop1x1=0,mirrorCrop9x16=0;
 // Scene-change boundaries detected at the sampling cadence. Timestamps align
 // with entries in timestamps; video_similarity() uses them as stable DTW
 // anchors (scene cuts survive re-encodes even when frames shift).
 std::vector<double> sceneChanges;
 // L3 verification thumbnails: 48x48 gray per kept frame, 1:1 with hashes[].
 // video_similarity() scores aligned frame pairs with SSIM on these (gated by
 // Hamming, blended) instead of Hamming alone. Empty = pre-v5 data or
 // hand-built fingerprints: scoring falls back to Hamming-only.
 static constexpr int kThumbSize=48;
 std::vector<std::uint8_t> thumb48;};
struct VideoCropFingerprint {
 std::vector<std::uint64_t> a4x3, a1x1, a9x16;
 std::vector<std::uint64_t> mirrorA4x3, mirrorA1x1, mirrorA9x16;
 std::vector<double> timestamps;
};
struct VideoSimilarityOptions { double thresholdPercent=50.0; double gapPenalty=8.0; double timeToleranceSeconds=2.0; double sceneBonus=0; GpuBackend* gpu=nullptr; std::atomic<bool>* gpuActivity=nullptr; VideoSimilarityStats* stats=nullptr;
  // 0.9.4.169 (V4): coverage-only gate on the post-blend cell similarity.
  // <0 = use thresholdPercent. Never lowers below thresholdPercent and never
  // affects the DTW score or the pair verdict.
  double coverageGate=-1; };
class VideoFingerprintEngine{
public:
 ~VideoFingerprintEngine();
   bool build(const std::string&,VideoFingerprint&,GpuBackend* gpu=nullptr,std::atomic<bool>* gpuActivity=nullptr,VideoBuildStats* stats=nullptr,
              const std::atomic<bool>* cancel=nullptr) const;
  bool buildFull(const std::string&,VideoFingerprint&,VideoCropFingerprint&,int decodeSize=96) const;
  // 0.9.4.172 (TemporalAnchorV1): independent anchor-index build (own
  // sequential sweep with the anchor plan, no persistent cache, no V3
  // fingerprint or cache touched). Returns false on cancel/failure.
  bool buildAnchorIndex(const std::string&,struct TemporalAnchorIndex&,VideoBuildStats* stats=nullptr,
                        const std::atomic<bool>* cancel=nullptr) const;
  // 0.9.4.156: video comparison policy (GUI Video tab). Stored per engine
  // and applied at build start (run snapshot). Default = Auto recommended.
  void setVideoPolicy(const VideoPolicy& p) const;
  // 0.9.4.201: broken-file recovery scan. Accepts playable trailing-incomplete
  // videos as truthful partial fingerprints without touching the environment.
  // Default false keeps the strict completeness contract unchanged.
  void setForceIncomplete(bool v) const { forceIncomplete_ = v; }
  // 0.9.4.184: configure AUTO video-decode policy for this scan. Unconfigured
  // engines keep the legacy environment-only behavior (direct tests are
  // unchanged). 0.9.4.185: the profile carries per-type buckets; known usable
  // buckets are reused, unknown eligible buckets are probed once per scan on
  // their first representative file, and actual per-type decode use is
  // accumulated for the profile's last-scan record. gpuEnabled=false
  // (CPU-only / GPU off) forces software; legacyProfileKnown/legacyPrefer
  // keep the 0.9.4.184 global record only as ineligible/unknown fallback.
  void setAdaptiveDecodeConfig(bool gpuEnabled,
                               const std::vector<VideoDecodeProfile>& knownBuckets,
                               bool legacyProfileKnown,bool legacyPreferHardware) const;
  // 0.9.4.185: called after the walk with the pending video paths (largest
  // first). Reads metadata only, picks one representative eligible file per
  // unknown type bucket, and runs the short HW/SW probes sequentially before
  // any decode worker starts, so probes never compete with scan decoding.
  // Ineligible tiny/short files never create or decide a bucket.
  void prepareAdaptiveDecode(const std::vector<std::string>& paths,
                             const std::atomic<bool>* cancel=nullptr) const;
  std::vector<VideoDecodeProbeResult> takeDecodeProbeResults() const;
  std::vector<std::pair<std::string,VideoDecodeBucketUsage>> takeDecodeBucketUsage() const;
 bool openPersistentCache(const std::string& sqlitePath) const;
 void closePersistentCache() const;
 void clearCache() const;
 std::size_t memoryCacheSize() const;
 // Read-only cache lookup (no decode on miss): lets callers attach cached
 // per-frame data (e.g. candidate anchors) without re-analyzing files.
  bool loadPersistent(const std::string&,std::uint64_t,std::uint64_t,VideoFingerprint&,VideoCropFingerprint*) const;
  bool peekThumb48(const std::string&,std::vector<std::uint8_t>&) const;
  // 0.9.4.173 (TemporalAnchorV2, directive S7/S8): memory-only anchor index
  // lookup (no decode, no persistent cache - anchor artifacts never touch the
  // video fingerprint cache format). Returns false on miss; the caller then
  // reports Not measured instead of decoding.
  bool peekAnchorIndex(const std::string&,std::uint64_t,std::uint64_t,struct TemporalAnchorIndex&) const;
  // Whether the anchor comparison path is armed for this scan (strategy opt-in
  // plus MSF_VIDEO_ANCHOR=1). When false the product path is byte-identical to
  // LegacyV3: no extra sweep, no index, no comparison.
  bool anchorComparisonArmed() const;
  int anchorStrategyId() const; // 0=off/LegacyV3, 1=V1, 2=V2
private:
  struct CacheEntry { std::uint64_t size=0, modified=0; std::string quickHash; VideoFingerprint fingerprint; VideoCropFingerprint crop; bool hasCrop=false; std::string policyId; TemporalAnchorIndex anchorIndex; bool hasAnchor=false; };
  static constexpr std::size_t kMemoryCacheMax = 64;
  mutable std::list<std::pair<std::string,CacheEntry>> cacheList_;
  mutable std::unordered_map<std::string,std::list<std::pair<std::string,CacheEntry>>::iterator> cacheMap_;
  mutable std::mutex cacheMutex_;
 mutable void* cacheDb_=nullptr;
 mutable void* loadStmt_=nullptr;
   // 0.9.4.156: policy whose fingerprints this engine currently builds.
   // Set once per scan before parallel analyze; read-only during the scan.
   mutable VideoPolicy videoPolicy_;
   mutable bool forceIncomplete_ = false; // 0.9.4.201: recovery scan partial-video opt-in
 mutable void* saveStmt_=nullptr;
 mutable std::mutex dbMutex_;
   static constexpr int kCacheFormatVersion=11;
 bool preparePersistentStatements() const;
 void finalizePersistentStatements() const;
  void savePersistent(const std::string&,std::uint64_t,std::uint64_t,const VideoFingerprint&,const VideoCropFingerprint*) const;
  bool memoryLookup(const std::string&,std::uint64_t,std::uint64_t,VideoFingerprint&,VideoCropFingerprint*,bool) const;
  void memoryStore(const std::string&,std::uint64_t,std::uint64_t,const VideoFingerprint&,const VideoCropFingerprint*,const TemporalAnchorIndex* anchor=nullptr) const;
  // 0.9.4.185: adaptive decode state (protected by decodeMutex_). build() is
  // called concurrently by video workers. Per-bucket decisions are reused
  // from the profile or learned once; only one probe runs at a time so its
  // timing is not competing with another probe.
  mutable std::mutex decodeMutex_;
  mutable std::condition_variable decodeCv_;
  mutable bool decodeAdaptive_ = false;
  mutable bool decodeGpuEnabled_ = true;
  mutable bool decodeLegacyKnown_ = false;
  mutable bool decodeLegacyPreferHardware_ = true;
  mutable bool decodePrepared_ = false;
  mutable bool decodeProbeBusy_ = false;
  mutable std::unordered_map<std::string,bool> decodeBucketPref_; // usable decided buckets
  mutable std::unordered_map<std::string,int> decodeBucketState_; // 1 probing, 3 unresolved this scan
  mutable std::vector<VideoDecodeProbeResult> decodeProbeResults_;
  mutable std::unordered_map<std::string,VideoDecodeBucketUsage> decodeBucketUsage_;
  mutable std::unordered_map<std::string,std::string> decodePathKey_;
  bool openDecoderWithDecodePolicy(const std::string& path,VideoDecoder& d,VideoInfo& info,
                                   const std::atomic<bool>* cancel,double* openMs) const;
  bool resolveDecodeMode(const std::string& path,const VideoInfo& info,
                         const std::atomic<bool>* cancel,bool& forceSoftware) const;
  VideoDecodeProbeResult probeDecodeBackends(const std::string& path,const VideoInfo& info,
                                             const std::string& key) const;
  void recordDecodeBucketUsage(const std::string& key,bool hwUsed,int hwFallbacks,double decodeMs) const;
};
double video_similarity(const VideoFingerprint&,const VideoFingerprint&,const VideoSimilarityOptions& options={});
double video_crop_similarity(const VideoFingerprint&, const VideoCropFingerprint&, const VideoFingerprint&, const VideoCropFingerprint&, const VideoSimilarityOptions& options={});
// L3 structural verification: mean SSIM over uniform 8x8 windows (MSSIM
// without Gaussian). Sub-8px edge strips are dropped, never stretched.
// Returns [0,1]. Pure function, no fingerprint state ??unit-testable.
double frame_ssim(const std::uint8_t* a, const std::uint8_t* b, int w, int h);
}
