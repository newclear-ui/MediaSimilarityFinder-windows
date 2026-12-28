#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
namespace msf {
struct VideoFrame { double timestamp=0; int width=0,height=0; std::vector<std::uint8_t> gray; };
struct ColorFrame { double timestamp=0; int width=0,height=0; std::vector<std::uint8_t> rgb; }; // 3 bytes/px, R,G,B order
struct VideoInfo { double duration=0; int width=0,height=0; double fps=0;
  // 0.9.4.167 (P1): stream start_time in seconds (0 when the stream starts
  // at zero or the value is unknown). Sampling targets are video-time
  // (0-based); the decoder converts to/from stream time with this offset.
  double startOffsetSec=0;
  // 0.9.4.185: classification metadata for the per-type video-decode policy.
  // codec is the FFmpeg decoder name (e.g. "h264", "hevc", "libdav1d");
  // bitDepth is 8 or higher (10 for 10-bit/HDR sources). Empty/8 when unknown.
  std::string codec;
  int bitDepth=8; };
// E-3B: executor-side counters. Kept separate from planner reasoning so the two
// can be reported independently, and so a rejected candidate is visible.
struct SparseSeekStats {
    long long seeks=0, seekFailures=0;
    long long decoded=0, emitted=0;
    long long landingViolations=0;  // first decoded frame later than requested
    double seekMs=0, decodeMs=0, convertMs=0, totalMs=0;
};
class VideoDecoder {
public:
    bool open(const std::string& path);
    bool info(VideoInfo& out) const;
    bool frameAt(double seconds,int width,int height,VideoFrame& out);
    // Decode multiple monotonically increasing timestamps from a single seek/decode pass.
    // cancel is polled between frames: a Stop landing mid-sweep winds down
    // promptly instead of decoding to the last timestamp (0.9.4.78). Null = run to the end.
    // 0.9.4.158 completeness contract (P0/P1): returns true only when every
    // requested sample was produced (EOF flush/drain included) and no cancel
    // landed mid-sweep, except trailing targets within endpoint-quantization
    // slack of the last decoded frame. Cancelled, truncated, or
    // decoder-error sweeps clear the output and return false, so callers
    // never fingerprint or cache a partial sample set as complete.
    // decodedOut (optional): receives the number of frames actually decoded
    // during the sweep, including intermediate frames that matched no target
    // and were discarded (so >= out.size() whenever FFmpeg decoded anything).
    // Null = do not report.
    // errorOut (optional, 0.9.4.164 P2): receives the number of decode-level
    // anomalies observed: rejected input packets (including EAGAIN drops,
    // which the sweep skips rather than draining for) and non-EOF demuxer
    // read errors. EAGAIN on receive is normal flow control, not an error.
    // Null = do not report.
    // noptsOut (optional, 0.9.4.166 P1): receives the number of decoded
    // frames with no presentation timestamp (NOPTS), where the sweep
    // substitutes the requested target time instead of a measured one.
    // Such samples carry assumed, not observed, timing. Null = do not
    // report. Currently counted only; fail-closed handling awaits field
    // frequency data.
    bool framesAt(const std::vector<double>& seconds,int width,int height,std::vector<VideoFrame>& out,
                  const std::atomic<bool>* cancel=nullptr,std::size_t* decodedOut=nullptr,std::size_t* errorOut=nullptr,std::size_t* noptsOut=nullptr);
    // Single-sweep fingerprint decode: one 96x96 pass plus software-derived
    // 32x32 frames (exact 3x3 box mean, same timestamps, 1:1 aligned). Halves
    // the full-file software decodes per fingerprint build (decode-bound 4K
    // files spent ~50% of build time on the second sweep). Derived 32px
    // frames are low-frequency equivalent for pHash (see parity test).
    // decodedOut is forwarded from the single 96x96 sweep; the software
    // 32x32 derive decodes nothing extra. errorOut and noptsOut are forwarded likewise.
    bool framesAt96Plus32(const std::vector<double>& seconds,std::vector<VideoFrame>& out96,std::vector<VideoFrame>& out32,
                          const std::atomic<bool>* cancel=nullptr,std::size_t* decodedOut=nullptr,std::size_t* errorOut=nullptr,std::size_t* noptsOut=nullptr);
    // Display path (previews): single frame converted to RGB24 instead of gray.
    // Fingerprint paths stay gray. Returns false without linked FFmpeg.
    bool frameAtColor(double seconds,int width,int height,ColorFrame& out);
    // E-3B executor: exact sparse seek, one seek per sample target.
    //
    // CONTRACT, which the planner depends on and which the E-3B brief requires:
    // this returns true only when the result is provably the same sample set the
    // production sequential sweep would have produced. Concretely the product
    // predicate (ft + 0.05 >= target) selects the first frame with
    // pts >= target - 0.05, so that frame is only reachable if the seek landed
    // at or before it. The landing invariant is therefore CHECKED here; on a
    // violation (for example a B-frame keyframe whose DTS preceded the request
    // while its first output PTS followed it) the executor retries one
    // keyframe earlier. If it still cannot land at or before target - 0.05
    // within the retry bound, it returns false rather than return a plausible
    // but different sample. That is what stops a fallback from being used to
    // excuse a pixel mismatch: a violated candidate is never produced at all.
    //
    // It never falls back to sequential internally. The caller decides, so a
    // fallback is visible in telemetry instead of being hidden inside the
    // decoder.
    bool framesAt96Plus32ExactSparse(const std::vector<double>& seconds,std::vector<VideoFrame>& out96,std::vector<VideoFrame>& out32,
                                     SparseSeekStats* stats=nullptr,const std::atomic<bool>* cancel=nullptr,
                                     std::size_t* errorOut=nullptr,std::size_t* noptsOut=nullptr);
    // E-3B: cheap facts the planner needs, computed from the already-open
    // format context. Neither decodes anything, and gopFramesFromIndex() reads
    // the container index rather than scanning packets, so planning stays far
    // cheaper than decoding. Returns <= 0 when the GOP cannot be established,
    // which the planner treats as GopUnavailable and therefore as sequential.
    std::string codecName() const;
    double gopFramesFromIndex() const;
    // 0.9.4.170 (F-2 re-review): hardware decode state for this file.
    // hwUsed() = at least one frame arrived via the HW path; hwBackend()
    // names the selected backend ("d3d11va", "d3d12va", "nvdec", "vulkan");
    // hwFallbacks() counts HW attempts abandoned back to software mid-sweep
    // (0 common). Hardware is attempted first (MSF_VIDEO_HW=off forces
    // software), and any pre-emit HW failure restarts the sweep in software,
    // so HW can never produce a different fingerprint — only an identical
    // one, or a clean sweep failure like any decode error.
    bool hwUsed() const;
    std::string hwBackend() const;
    int hwFallbacks() const;
    // True when the current open decoder failed on a HW frame before any
    // frame was emitted (clean software-retry signal for the caller).
    bool hwFailedPreEmit() const;
    // Close + reopen the same path with hardware unconditionally disabled.
    // Used for the one software retry after a pre-emit HW failure.
    bool reopenSoftware();
    // 0.9.4.184: per-instance software-only choice used by the adaptive
    // decode probe/policy without mutating the process-wide environment.
    void setForceSoftware(bool force) { hwForcedOff_ = force; }
    // 0.9.4.201: per-instance broken-file recovery mode. When enabled, a
    // trailing-incomplete but playable video sweep is accepted as a truthful
    // partial fingerprint (same semantics as MSF_VIDEO_FORCE_INCOMPLETE=1,
    // without mutating the process environment).
    void setForceIncomplete(bool force) { forceIncomplete_ = force; }
    // 0.9.4.185: true when this open instance selected a hardware decode
    // context (prior to any pre-emit software fallback). Lets the adaptive
    // policy avoid reopening an already-software decoder.
    bool hardwarePathActive() const;
    // 0.9.4.197: true when the last framesAt() accepted missing trailing
    // targets only because MSF_VIDEO_FORCE_INCOMPLETE was enabled (partial
    // fingerprint). Reset at each framesAt() entry; default false.
    bool forcedIncomplete() const { return forcedIncomplete_; }
    // Process-wide hardware device probe (Windows + FFmpeg only). Creates the
    // selected device once; later calls are free. Returns true when the
    // requested HW device is usable. Never throws, never decodes.
    // 0.9.4.177 (P0): last successful sweep stage split (measured ms, not
    // zero-filled when a path did not run).
    double sweepHwDownloadMs() const;
    double sweepSwsMs() const;
    // 0.9.4.180 (P2 profiling): time spent deriving the 32x32 box-reduced
    // frames from the 96x96 sweep output (included in decodeMs, split out for
    // bottleneck attribution; 0 when the stage did not run).
    double sweepDerive32Ms() const;
    static bool probeHwDevice();
    // Backend name of the probed device ("d3d11va"/"d3d12va"/"nvdec"/"vulkan")
    // or empty when unusable.
    static std::string probeHwBackend();
    void close();
private:
#ifdef MSF_HAS_FFMPEG
    void* fmt_=nullptr; void* codec_=nullptr; void* frame_=nullptr; void* sws_=nullptr;
    int stream_=-1;
    // 0.9.4.170 (F-2): per-file HW state. hwDev_ borrows the process-wide
    // D3D11VA device (never owned here); hwActive_ = this file decodes via
    // HW until proven otherwise.
    void* hwDev_=nullptr; bool hwActive_=false;
    // 0.9.4.177 (P0): last sweep stage split.
    double hwDownloadMs_=0, swsMs_=0;
    // 0.9.4.180 (P2 profiling): 96x96 -> 32x32 derivation inside the sweep.
    double derive32Ms_=0;
#endif
    std::string path_;
    VideoInfo info_;
    // 0.9.4.170 (F-2): set on the first transferred HW frame; sticky.
    bool hwUsed_=false; std::string hwBackend_; int hwFallbacks_=0;
    // Set when a HW frame failed to transfer before any frame was emitted.
    bool hwFailedPreEmit_=false;
    // 0.9.4.176: MSF_VIDEO_HW=d3d12va opts into FFmpeg D3D12VA decode
    // (default d3d11va unchanged); hardware frames may be D3D11 or D3D12.
    // 0.9.4.179 (P3): MSF_VIDEO_HW=nvdec (CUDA/NVDEC) and =vulkan (Vulkan
    // Video) are additional opt-in backends; hardware frames may be D3D11,
    // D3D12, CUDA, or Vulkan. MSF_VIDEO_HW=off forces software. Anything
    // else tries the default D3D11VA hardware path first.
    bool hwForcedOff_=false;
    bool forceIncomplete_=false;
    bool forcedIncomplete_=false;
};
}
