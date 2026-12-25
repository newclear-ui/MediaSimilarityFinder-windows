// G2 (0.9.4.187): exact sparse 4K H.264 / HEVC / AV1 parity + fallback proof.
//
// Generates one short 4K 30 fps clip per codec with an encoder-capable ffmpeg
// discovered on PATH (or MSF_TEST_FFMPEG), never assuming the first PATH hit has
// software encoders. Writes the clips under D:/Temp/OpenCodeWork when available.
// Then proves three things against the real production paths:
//   1. Executor parity: framesAt96Plus32ExactSparse produces the same 96x96 and
//      32x32 pixels and timestamps as the sequential framesAt96Plus32 sweep,
//      in both default (hardware-first) and forced-software decode modes.
//   2. Fingerprint parity: VideoFingerprintEngine::build in sparse-candidate
//      mode matches the sequential fingerprint for H.264, while HEVC/AV1 take
//      the explicit codec-gate fallback; adaptive/default mode stays sequential.
//   3. Scan telemetry: a real MediaSearchEngine::scan on the same 3 clips emits
//      sequential-identical fingerprints and benchmark-JSON sampling telemetry
//      that counts the sparse acceptance and the explicit HEVC/AV1 fallbacks.
//
// The default ExactnessPolicy::RefuseAll and production sequential default are
// asserted unchanged. When ffmpeg or a software encoder is unavailable the
// test returns 77 (CTest SKIP, environment-gated like other media fixtures).
#include "../src/proc_capture.h"
#include "../src/video_decoder.h"
#include "../src/video_sampling.h"
#include "../src/video_sampling_planner.h"
#include "../src/video_fingerprint.h"
#include "../src/media_search_engine.h"
#include "../src/path_utils.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int gChecks = 0, gFails = 0;
void check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) { ++gFails; std::printf("  [FAIL] %s\n", what.c_str()); }
    else std::printf("  [ok] %s\n", what.c_str());
}

std::string getEnv(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}
void setEnv(const char* name, const std::string& value) {
    _putenv_s(name, value.c_str());
}

std::string quotePath(const fs::path& p) {
    return std::string("\"") + p.string() + "\"";
}

std::string gFfmpegPath;

bool hasRequired4kEncoders(const std::string& encoderListing) {
    return encoderListing.find("libx264") != std::string::npos &&
           encoderListing.find("libx265") != std::string::npos &&
           (encoderListing.find("libsvtav1") != std::string::npos ||
            encoderListing.find("libaom-av1") != std::string::npos);
}

bool probeEncoderCapability(const fs::path& candidate) {
    std::string listing;
    const std::string cmd = quotePath(candidate) + " -hide_banner -encoders";
    if (!msf::captureSilent(cmd, listing, 10000)) return false;
    return hasRequired4kEncoders(listing);
}

std::string resolveFfmpeg() {
    if (const char* overridePath = std::getenv("MSF_TEST_FFMPEG")) {
        std::error_code ec;
        if (*overridePath && fs::is_regular_file(overridePath, ec)) return overridePath;
    }
    const char* pathEnv = std::getenv("PATH");
    if (!pathEnv) return {};
    const std::string path(pathEnv);
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find(';', start);
        std::string dir = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"')
            dir = dir.substr(1, dir.size() - 2);
        if (!dir.empty()) {
            std::error_code ec;
            const fs::path cand = fs::path(dir) / "ffmpeg.exe";
            if (fs::is_regular_file(cand, ec)) {
                // Build scripts prepend vcpkg's reduced ffmpeg; a full system
                // ffmpeg may still be later on PATH. Probe every candidate.
                if (probeEncoderCapability(cand)) return cand.string();
                std::printf("  ffmpeg candidate skipped (missing libx264/libx265/AV1): %s\n",
                            cand.string().c_str());
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return {};
}

bool runEncode(const std::string& args, std::string& detail) {
    // Resolve ffmpeg from PATH because CreateProcess searches the executable's
    // own directory first (the build tree may hold a reduced vcpkg ffmpeg with
    // no libx264/libx265/AV1 encoders). -loglevel info keeps output non-empty on
    // success so captureSilent's non-empty-output contract holds; on error the
    // tail is kept for the skip/fail diagnostic. captureSilent uses
    // CREATE_NO_WINDOW.
    const std::string cmd = quotePath(fs::path(gFfmpegPath)) +
                            " -hide_banner -nostats -loglevel info -y " + args;
    std::string out;
    const bool ok = msf::captureSilent(cmd, out, 120000);
    if (!ok) {
        detail = out.size() > 400 ? out.substr(out.size() - 400) : out;
        std::printf("  encode failed: %s\n", detail.c_str());
    }
    return ok;
}

bool sameFrames(const std::vector<msf::VideoFrame>& a, const std::vector<msf::VideoFrame>& b) {
    if (a.size() != b.size() || a.empty()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].timestamp != b[i].timestamp || a[i].width != b[i].width ||
            a[i].height != b[i].height || a[i].gray != b[i].gray)
            return false;
    }
    return true;
}

bool sameFingerprint(const msf::VideoFingerprint& a, const msf::VideoFingerprint& b) {
    return a.duration == b.duration && a.timestamps == b.timestamps &&
           a.hashes == b.hashes && a.mirrorHashes == b.mirrorHashes &&
           a.crop4x3 == b.crop4x3 && a.crop1x1 == b.crop1x1 && a.crop9x16 == b.crop9x16 &&
           a.mirrorCrop4x3 == b.mirrorCrop4x3 && a.mirrorCrop1x1 == b.mirrorCrop1x1 &&
           a.mirrorCrop9x16 == b.mirrorCrop9x16 &&
           a.sceneChanges == b.sceneChanges && a.thumb48 == b.thumb48;
}

std::string jsonSlice(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\":{";
    const auto p = json.find(needle);
    if (p == std::string::npos) return {};
    std::size_t i = p + needle.size() - 1;
    int depth = 0;
    for (; i < json.size(); ++i) {
        if (json[i] == '{') ++depth;
        else if (json[i] == '}') { --depth; if (depth == 0) { ++i; break; } }
    }
    return json.substr(p, i - p);
}

long long jsonInt(const std::string& slice, const std::string& key) {
    const std::string needle = "\"" + key + "\":";
    const auto p = slice.find(needle);
    if (p == std::string::npos) return -999999;
    const char* s = slice.c_str() + p + needle.size();
    char* end = nullptr;
    const long long v = std::strtoll(s, &end, 10);
    return end == s ? -999999 : v;
}

struct Clip {
    std::string name;
    std::string path;
    std::string expectedCodec;
    int expectedBitDepth = 8;
    bool blockedByCandidateGate = false;
    msf::SamplingDecision expectedCandidateDecision = msf::SamplingDecision::SparseSeekCandidate;
    msf::SamplingReason expectedCandidateReason = msf::SamplingReason::ExactnessUnverified;
    msf::SamplingDecision expectedPlannerDecision = msf::SamplingDecision::SequentialPreferred;
    msf::SamplingReason expectedPlannerReason = msf::SamplingReason::GOPUnknown;
};

struct ScanSnap {
    bool ok = false;
    std::string json;
    std::map<std::string, msf::MediaFile> byName;
    msf::SearchReport report;
};

} // namespace

int main() {
#ifdef _WIN32
    fs::path root;
    if (fs::exists("D:/Temp/OpenCodeWork")) root = "D:/Temp/OpenCodeWork/msf_sparse_4k_test";
    else root = fs::temp_directory_path() / "msf_sparse_4k_test";
#else
    fs::path root = fs::temp_directory_path() / "msf_sparse_4k_test";
#endif
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "media", ec);

    const std::string savedSampling = getEnv("MSF_VIDEO_SAMPLING");
    const std::string savedHw = getEnv("MSF_VIDEO_HW");
    const std::string savedAnchor = getEnv("MSF_VIDEO_ANCHOR");
    const std::string savedStructure = getEnv("MSF_VIDEO_STRUCTURE");
    setEnv("MSF_VIDEO_ANCHOR", "");
    setEnv("MSF_VIDEO_STRUCTURE", "");
    setEnv("MSF_VIDEO_SAMPLING", "off");

    std::printf("G2 4K exact sparse parity/fallback proof (root=%s)\n", root.string().c_str());
    gFfmpegPath = resolveFfmpeg();
    if (gFfmpegPath.empty()) {
        std::printf("video_sparse_4k=skipped (no encoder-capable ffmpeg found on PATH; "
                    "need libx264/libx265 and libsvtav1/libaom-av1; set MSF_TEST_FFMPEG to override)\n");
        setEnv("MSF_VIDEO_SAMPLING", savedSampling);
        setEnv("MSF_VIDEO_HW", savedHw);
        setEnv("MSF_VIDEO_ANCHOR", savedAnchor);
        setEnv("MSF_VIDEO_STRUCTURE", savedStructure);
        fs::remove_all(root, ec);
        return 77;
    }
    std::printf("ffmpeg=%s\n", gFfmpegPath.c_str());

    // ---- generate one 4K 30 fps clip per codec ----
    Clip h264{"h264_4k_4s.mp4", (root / "media" / "h264_4k_4s.mp4").string(), "h264", 8, false,
              msf::SamplingDecision::SparseSeekCandidate, msf::SamplingReason::ExactnessUnverified,
              msf::SamplingDecision::SequentialPreferred, msf::SamplingReason::GOPUnknown};
    Clip hevc{"hevc_4k_4s_10bit.mp4", (root / "media" / "hevc_4k_4s_10bit.mp4").string(), "hevc", 10, true,
              msf::SamplingDecision::SequentialPreferred, msf::SamplingReason::HEVCFallback,
              msf::SamplingDecision::SequentialPreferred, msf::SamplingReason::HEVCFallback};
    Clip av1{"av1_4k_4s_10bit.mp4", (root / "media" / "av1_4k_4s_10bit.mp4").string(), "libdav1d", 10, true,
             msf::SamplingDecision::SparseSeekUnavailable, msf::SamplingReason::SparseUnsupported,
             msf::SamplingDecision::SparseSeekUnavailable, msf::SamplingReason::SparseUnsupported};

    std::string detail;
    const std::string src = "-f lavfi -i \"testsrc2=size=3840x2160:rate=30:duration=4\" ";
    const bool ok264 = runEncode(src + "-c:v libx264 -preset veryfast -crf 24 -pix_fmt yuv420p "
                                 "-x264-params keyint=30:min-keyint=30:scenecut=0:bframes=3:ref=4 "
                                 "-movflags +faststart " + quotePath(h264.path), detail);
    const bool ok265 = runEncode(src + "-c:v libx265 -preset ultrafast -crf 30 -pix_fmt yuv420p10le "
                                 "-x265-params keyint=30:min-keyint=30:open-gop=1:bframes=3:log-level=error "
                                 "-tag:v hvc1 -movflags +faststart " + quotePath(hevc.path), detail);
    bool okAv1 = runEncode(src + "-c:v libsvtav1 -preset 10 -crf 45 -g 30 -pix_fmt yuv420p10le "
                           "-movflags +faststart " + quotePath(av1.path), detail);
    if (!okAv1) {
        okAv1 = runEncode(src + "-c:v libaom-av1 -cpu-used 8 -row-mt 1 -b:v 0 -crf 45 -g 30 "
                          "-pix_fmt yuv420p10le -movflags +faststart " + quotePath(av1.path), detail);
    }
    if (!ok264 || !ok265 || !okAv1) {
        std::printf("video_sparse_4k=skipped (ffmpeg or software encoder unavailable: "
                    "libx264=%d libx265=%d av1=%d)\n%s\n", (int)ok264, (int)ok265, (int)okAv1,
                    detail.c_str());
        setEnv("MSF_VIDEO_SAMPLING", savedSampling);
        setEnv("MSF_VIDEO_HW", savedHw);
        setEnv("MSF_VIDEO_ANCHOR", savedAnchor);
        setEnv("MSF_VIDEO_STRUCTURE", savedStructure);
        fs::remove_all(root, ec);
        return 77;
    }

    const std::vector<Clip> clips = {h264, hevc, av1};

    // ---- 1. decoder-level exact sparse parity, default and forced-SW ----
    std::printf("\n[1] executor parity (sequential vs exact sparse)\n");
    const std::vector<std::pair<std::string, std::string>> decodeModes = {
        {"default", "auto"}, {"sw", "off"}};
    for (const auto& clip : clips) {
        for (const auto& dm : decodeModes) {
            setEnv("MSF_VIDEO_HW", dm.second);
            msf::VideoDecoder seq;
            check(seq.open(clip.path), clip.name + " " + dm.first + ": sequential open");
            msf::VideoInfo info;
            check(seq.info(info), clip.name + " " + dm.first + ": sequential info");
            check(seq.codecName() == clip.expectedCodec, clip.name + " " + dm.first + ": codec " + clip.expectedCodec);
            check(info.width == 3840 && info.height == 2160, clip.name + " " + dm.first + ": 3840x2160");
            check(info.bitDepth == clip.expectedBitDepth, clip.name + " " + dm.first + ": bitDepth");
            const auto plan = msf::make_sample_plan(info.duration);
            check(plan.timestamps.size() >= 4, clip.name + " " + dm.first + ": sample plan");
            std::vector<msf::VideoFrame> s96, s32;
            std::size_t sdec = 0, serr = 0, snopts = 0;
            const bool seqOk = seq.framesAt96Plus32(plan.timestamps, s96, s32, nullptr, &sdec, &serr, &snopts);
            check(seqOk && sdec > 0 && serr == 0 && snopts == 0,
                  clip.name + " " + dm.first + ": sequential sweep complete");
            check(s96.size() == plan.timestamps.size() && s32.size() == s96.size(),
                  clip.name + " " + dm.first + ": sequential sample count");

            msf::VideoDecoder sp;
            check(sp.open(clip.path), clip.name + " " + dm.first + ": sparse open");
            std::vector<msf::VideoFrame> p96, p32;
            msf::SparseSeekStats ss;
            std::size_t perr = 0, pnopts = 0;
            const bool spOk = sp.framesAt96Plus32ExactSparse(plan.timestamps, p96, p32, &ss,
                                                             nullptr, &perr, &pnopts);
            check(spOk, clip.name + " " + dm.first + ": exact sparse accepted");
            check(ss.seeks >= 1 && ss.seekFailures == 0 && ss.landingViolations == 0,
                  clip.name + " " + dm.first + ": sparse seek/landing stats clean");
            check(perr == 0 && pnopts == 0, clip.name + " " + dm.first + ": sparse decode anomalies 0");
            check(sameFrames(s96, p96), clip.name + " " + dm.first + ": 96x96 pixels+timestamps identical");
            check(sameFrames(s32, p32), clip.name + " " + dm.first + ": 32x32 pixels+timestamps identical");
            std::printf("    %s %s: hwUsed seq=%d sparse=%d seeks=%lld decoded=%lld/%zu\n",
                        clip.name.c_str(), dm.first.c_str(), (int)seq.hwUsed(), (int)sp.hwUsed(),
                        ss.seeks, ss.decoded, sdec);
        }
    }

    // ---- 2. VideoFingerprintEngine: fingerprint equality + explicit fallback ----
    std::printf("\n[2] fingerprint engine (off vs sparse-candidate vs adaptive)\n");
    setEnv("MSF_VIDEO_HW", "off"); // deterministic software path (executor SW proven above)
    // A 1-second short-form interval gives the 4 s clips five sample targets
    // instead of the default two, so the 4K candidate exercises multiple seeks.
    msf::VideoPolicy testPolicy;
    testPolicy.shortIntervalSec = 1.0;
    for (const auto& clip : clips) {
        auto buildWith = [&](const char* mode, msf::VideoFingerprint& fp, msf::VideoBuildStats& st) {
            setEnv("MSF_VIDEO_SAMPLING", mode);
            msf::VideoFingerprintEngine eng; // fresh engine: no memory-cache carryover
            eng.setVideoPolicy(testPolicy);
            return eng.build(clip.path, fp, nullptr, nullptr, &st);
        };
        msf::VideoFingerprint fpOff, fpCand, fpPlan;
        msf::VideoBuildStats stOff, stCand, stPlan;
        check(buildWith("off", fpOff, stOff), clip.name + ": off build");
        check(stOff.planDecision == (int)msf::SamplingDecision::SequentialPreferred &&
                  stOff.planReason == (int)msf::SamplingReason::PlannerDisabled &&
                  !stOff.planSparseAccepted && !stOff.planSparseRejected,
              clip.name + ": off telemetry PlannerDisabled");
        check(buildWith("sparse-candidate", fpCand, stCand), clip.name + ": sparse-candidate build");
        check(sameFingerprint(fpOff, fpCand), clip.name + ": sparse-candidate fingerprint identical to off");
        check(stCand.planDecision == (int)clip.expectedCandidateDecision,
              clip.name + ": candidate decision " + msf::samplingDecisionName(clip.expectedCandidateDecision));
        check(stCand.planReason == (int)clip.expectedCandidateReason,
              clip.name + ": candidate reason " + msf::samplingReasonName(clip.expectedCandidateReason));
        check(stCand.planSparseAccepted == !clip.blockedByCandidateGate && !stCand.planSparseRejected,
              clip.name + ": candidate accepted flag");
        check(stCand.planSparseLandingViolations == 0, clip.name + ": candidate landing violations 0");
        if (!clip.blockedByCandidateGate) {
            check(stCand.planSparseSeeks >= 5 && stCand.planSparseDecoded > 0,
                  clip.name + ": candidate sparse seeks/decoded recorded (>=5 targets)");
        } else {
            check(stCand.planSparseSeeks == 0 && stCand.planSparseDecoded == 0,
                  clip.name + ": blocked codec never seeks");
        }
        check(buildWith("adaptive", fpPlan, stPlan), clip.name + ": adaptive build");
        check(sameFingerprint(fpOff, fpPlan), clip.name + ": adaptive fingerprint identical to off");
        check(stPlan.planDecision == (int)clip.expectedPlannerDecision,
              clip.name + ": planner decision " + msf::samplingDecisionName(clip.expectedPlannerDecision));
        check(stPlan.planReason == (int)clip.expectedPlannerReason,
              clip.name + ": planner reason " + msf::samplingReasonName(clip.expectedPlannerReason));
        check(!stPlan.planSparseAccepted && !stPlan.planSparseRejected && stPlan.planSparseSeeks == 0,
              clip.name + ": default RefuseAll keeps planner on sequential");
        std::printf("    %s: off..candidate equal=%d candidate(%s/%s accepted=%d rejected=%d seeks=%lld) "
                    "planner(%s/%s)\n",
                    clip.name.c_str(), (int)sameFingerprint(fpOff, fpCand),
                    msf::samplingDecisionName((msf::SamplingDecision)stCand.planDecision),
                    msf::samplingReasonName((msf::SamplingReason)stCand.planReason),
                    (int)stCand.planSparseAccepted, (int)stCand.planSparseRejected,
                    stCand.planSparseSeeks,
                    msf::samplingDecisionName((msf::SamplingDecision)stPlan.planDecision),
                    msf::samplingReasonName((msf::SamplingReason)stPlan.planReason));
    }
    setEnv("MSF_VIDEO_SAMPLING", "off");

    // ---- 3. production scan: fingerprints + benchmark JSON sampling telemetry ----
    std::printf("\n[3] production MediaSearchEngine::scan telemetry\n");
    auto runScan = [&](const char* mode, const std::string& appName) {
        ScanSnap snap;
        setEnv("MSF_VIDEO_SAMPLING", mode);
        const fs::path appDir = root / "apps" / appName;
        fs::create_directories(appDir, ec);
        msf::MediaSearchEngine engine;
        if (!engine.openIndexForRoot(root.string() + "/media", appDir.string())) return snap;
        engine.setVideoPolicy(testPolicy);
        msf::ScanControl ctl;
        ctl.scanImages = false;
        ctl.scanVideos = true;
        ctl.buildVersion = "g2-test";
        snap.report = engine.scan(root.string() + "/media", 8, &ctl);
        snap.json = engine.telemetryJson();
        for (const auto& f : engine.files()) {
            const fs::path p = msf::path_from_utf8(f.path);
            snap.byName[p.filename().string()] = f;
        }
        engine.close();
        snap.ok = true;
        return snap;
    };
    const ScanSnap offSnap = runScan("off", "off");
    const ScanSnap candSnap = runScan("sparse-candidate", "candidate");
    check(offSnap.ok && offSnap.report.analyzed == 3 && offSnap.report.failed == 0,
          "scan off analyzed 3 / failed 0");
    check(candSnap.ok && candSnap.report.analyzed == 3 && candSnap.report.failed == 0,
          "scan sparse-candidate analyzed 3 / failed 0");
    check(offSnap.byName.size() == 3 && candSnap.byName.size() == 3, "scan stored 3 media files");
    if (offSnap.ok && candSnap.ok) {
        for (const auto& clip : clips) {
            const auto a = offSnap.byName.find(clip.name);
            const auto b = candSnap.byName.find(clip.name);
            const bool found = a != offSnap.byName.end() && b != candSnap.byName.end();
            check(found, clip.name + ": present in both scans");
            if (found) {
                const auto& x = a->second; const auto& y = b->second;
                const bool equal = x.duration == y.duration &&
                    x.fingerprint == y.fingerprint && x.mirrorFingerprint == y.mirrorFingerprint &&
                    x.crop4x3 == y.crop4x3 && x.crop1x1 == y.crop1x1 && x.crop9x16 == y.crop9x16 &&
                    x.mirrorCrop4x3 == y.mirrorCrop4x3 && x.mirrorCrop1x1 == y.mirrorCrop1x1 &&
                    x.mirrorCrop9x16 == y.mirrorCrop9x16 && x.anchors == y.anchors;
                check(equal, clip.name + ": scan stored fingerprint identical (off vs sparse-candidate)");
            }
        }
    }
    const std::string samp = jsonSlice(candSnap.json, "sampling");
    check(!samp.empty(), "benchmark JSON has sampling object");
    check(jsonInt(samp, "total") == 3, "sampling total=3");
    check(jsonInt(samp, "sparseSelected") == 1, "sampling sparseSelected=1 (h264)");
    check(jsonInt(samp, "sequential") == 1, "sampling sequential=1 (hevc fallback)");
    check(jsonInt(samp, "unavailable") == 1, "sampling unavailable=1 (av1 fallback)");
    check(jsonInt(samp, "sparseAccepted") == 1, "sampling sparseAccepted=1");
    check(jsonInt(samp, "sparseRejected") == 0, "sampling sparseRejected=0");
    check(jsonInt(samp, "landingViolationFiles") == 0, "sampling landingViolationFiles=0");
    check(jsonInt(samp, "sparseSeeks") >= 5 && jsonInt(samp, "sparseDecodedFrames") > 0,
          "sampling sparse seeks >=5 / decoded > 0");
    check(jsonInt(samp, "ExactnessUnverified") == 1, "sampling reason ExactnessUnverified=1");
    check(jsonInt(samp, "HEVCFallback") == 1, "sampling reason HEVCFallback=1");
    check(jsonInt(samp, "SparseUnsupported") == 1, "sampling reason SparseUnsupported=1");

    // ---- 4. executor rejection/cancel edge contracts ----
    std::printf("\n[4] exact sparse rejection/cancel edges\n");
    {
        msf::VideoDecoder edge;
        check(edge.open(h264.path), "edge: open h264");
        std::vector<msf::VideoFrame> e96, e32;
        msf::SparseSeekStats es;
        check(!edge.framesAt96Plus32ExactSparse({}, e96, e32, &es, nullptr, nullptr, nullptr),
              "empty target list rejected");
        check(e96.empty() && e32.empty(), "empty target outputs cleared");
        std::atomic<bool> cancelled{true};
        check(!edge.framesAt96Plus32ExactSparse({0.0, 1.0}, e96, e32, &es, &cancelled, nullptr, nullptr),
              "pre-cancelled sparse rejected");
        check(e96.empty() && e32.empty(), "cancelled outputs cleared");
        msf::VideoInfo edgeInfo;
        check(edge.info(edgeInfo), "edge: open video info");
        const std::vector<double> beyond = {edgeInfo.duration + 30.0};
        check(!edge.framesAt96Plus32ExactSparse(beyond, e96, e32, &es, nullptr, nullptr, nullptr),
              "target beyond EOF rejected");
        check(e96.empty() && e32.empty(), "rejected outputs cleared");
    }

    // ---- policy invariant ----
    check(msf::exactnessPolicy() == msf::ExactnessPolicy::RefuseAll,
          "default ExactnessPolicy remains RefuseAll");
    check(!msf::sparseCandidateCodecAllowed("hevc") && !msf::sparseCandidateCodecAllowed("libdav1d"),
          "candidate codec gate remains conservative for HEVC/AV1");

    setEnv("MSF_VIDEO_SAMPLING", savedSampling);
    setEnv("MSF_VIDEO_HW", savedHw);
    setEnv("MSF_VIDEO_ANCHOR", savedAnchor);
    setEnv("MSF_VIDEO_STRUCTURE", savedStructure);
    fs::remove_all(root, ec);
    std::printf("\nvideo_sparse_4k=%s checks=%d\n", gFails ? "FAIL" : "ok", gChecks);
    return gFails ? 1 : 0;
}
