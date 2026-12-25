// 0.9.4.170 (F-2): hardware decode must produce byte-identical fingerprints
// or cleanly fall back to software. Synthetic textured fixture: build with
// MSF_VIDEO_HW=off (software), default hardware (D3D11VA), D3D12VA, NVDEC
// (CUDA), and Vulkan Video; hashes must match SW exactly whenever a HW path
// actually produced the frame.
//
// 0.9.4.177 (P0): stage-split probe mode with argv[1] = existing video path.
// 0.9.4.179 (P3): NVDEC and Vulkan Video added to the parity gate.
#include "video_fingerprint.h"
#include "test_support.h"
#include "video_decoder.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

static void setEnv(const char* k, const char* v) {
#if defined(_WIN32)
  if (v) _putenv_s(k, v);
  else _putenv_s(k, "");
#else
  if (v) setenv(k, v, 1);
  else unsetenv(k);
#endif
}

static void printStats(const char* tag, const msf::VideoBuildStats& st,
                       const msf::VideoFingerprint& vf) {
  std::cout << "  [info] " << tag << " kept=" << vf.hashes.size()
            << " decoded=" << st.decodedFrames << " sampled=" << st.sampledFrames
            << " hwUsed=" << st.hwUsed << " backend=" << st.hwBackend
            << " decodeMs=" << st.decodeMs << " hwDownloadMs=" << st.hwDownloadMs
            << " swsMs=" << st.swsMs << "\n";
}

static bool sameFingerprint(const msf::VideoFingerprint& a,
                            const msf::VideoFingerprint& b) {
  return a.hashes == b.hashes && a.timestamps == b.timestamps;
}

int main(int argc, char** argv) {
  std::error_code ec;
  const auto d = fs::path("D:/Temp/OpenCodeWork/msf_video_hw");
  fs::create_directories(d, ec);
  const bool useArg = argc > 1;
  const std::string clip = useArg ? std::string(argv[1]) : (d / "clip.mp4").string();
  if (!useArg) {
    // Textured moving content catches resize/range differences that a flat
    // two-colour fixture cannot.
    const std::string gen = std::string("ffmpeg -hide_banner -loglevel error -y"
        " -f lavfi -i \"testsrc2=size=320x180:rate=10:duration=3,format=yuv420p\""
        " -c:v h264_mf -pix_fmt yuv420p -movflags +faststart \"") + clip + "\"";
    if (runTestCommand(gen.c_str()) != 0 || !fs::exists(clip, ec)) {
      std::cerr << "fixture generation failed (environment)\n";
      return 2;
    }
  } else if (!fs::exists(clip, ec)) {
    std::cerr << "input missing: " << clip << "\n";
    return 2;
  }

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::string token = std::to_string((long long)stamp);
  auto build = [&](const char* tag, const char* hw,
                   msf::VideoFingerprint& vf, msf::VideoBuildStats& st) -> bool {
    setEnv("MSF_VIDEO_HW", hw);
    msf::VideoFingerprintEngine e;
    if (!e.openPersistentCache((d / (std::string(tag) + "_" + token + ".sqlite")).string()))
      return false;
    const bool ok = e.build(clip, vf, nullptr, nullptr, &st);
    e.closePersistentCache();
    return ok;
  };

  msf::VideoFingerprint sw;
  msf::VideoBuildStats sst;
  if (!build("sw", "off", sw, sst) || sw.hashes.empty()) {
    std::cerr << "sw build failed\n"; return 4;
  }
  printStats("sw", sst, sw);

  auto checkHw = [&](const char* tag, const char* env, const char* label,
                     int rc) -> int {
    msf::VideoFingerprint vf;
    msf::VideoBuildStats st;
    if (!build(tag, env, vf, st)) {
      std::cerr << label << " build failed\n"; return rc;
    }
    printStats(label, st, vf);
    if (sw.hashes.size() != vf.hashes.size()) {
      std::cerr << label << " kept count differs\n"; return rc + 1;
    }
    if (!st.hwUsed) {
      if (!sameFingerprint(sw, vf)) {
        std::cerr << label << " sw/sw mismatch\n"; return rc + 2;
      }
      std::cout << "  [info] " << label
                << " not engaged; sw determinism pinned\n";
    } else {
      if (!sameFingerprint(sw, vf)) {
        std::cerr << label << " hw mismatch\n"; return rc + 3;
      }
      std::cout << "  [ok] " << label << " identical to sw ("
                << st.hwBackend << ")\n";
    }
    return 0;
  };

  if (int rc = checkHw("hw", nullptr, "hw", 6)) return rc;
  if (int rc = checkHw("d3d12", "d3d12va", "d3d12", 12)) return rc;
  if (int rc = checkHw("nvdec", "nvdec", "nvdec", 16)) return rc;
  if (int rc = checkHw("vulkan", "vulkan", "vulkan", 20)) return rc;
  setEnv("MSF_VIDEO_HW", nullptr);
  // 0.9.4.185: type classification and representative eligibility checks.
  {
    msf::VideoInfo vi;
    vi.duration = 10.0; vi.width = 1920; vi.height = 1080; vi.codec = "h264"; vi.bitDepth = 8;
    if (msf::videoDecodeBucketKey(vi) != "h264_hd") { std::cerr << "bucket key h264_hd\n"; return 36; }
    vi.width = 3840; vi.height = 2160; vi.codec = "hevc"; vi.bitDepth = 10;
    if (msf::videoDecodeBucketKey(vi) != "hevc_uhd_10") { std::cerr << "bucket key hevc_uhd_10\n"; return 37; }
    vi.width = 1280; vi.height = 720; vi.codec = "libdav1d"; vi.bitDepth = 8;
    if (msf::videoDecodeBucketKey(vi) != "av1_hd") { std::cerr << "bucket key av1_hd\n"; return 38; }
    vi.duration = 7.99; vi.width = 640; vi.height = 360; vi.codec = "h264";
    if (msf::videoDecodeProbeEligible(vi)) { std::cerr << "short clip must be ineligible\n"; return 39; }
    vi.duration = 8.0;
    if (!msf::videoDecodeProbeEligible(vi)) { std::cerr << "8s 640x360 must be eligible\n"; return 40; }
    vi.width = 320; vi.height = 180;
    if (msf::videoDecodeProbeEligible(vi)) { std::cerr << "tiny clip must be ineligible\n"; return 41; }
  }
  // 0.9.4.184/185: adaptive decode policy. With no explicit env, gpuEnabled=false
  // (CPU-only / GPU-off) must force software even though a HW device exists;
  // a stored per-type SW bucket must do the same; a legacy global SW record
  // is the fallback for an ineligible 3 s clip. Output stays byte-identical
  // to the baseline SW fingerprint.
  msf::VideoInfo clipInfo;
  {
    msf::VideoDecoder infoD;
    infoD.setForceSoftware(true);
    if (!infoD.open(clip) || !infoD.info(clipInfo)) { std::cerr << "clip info failed\n"; return 42; }
    infoD.close();
  }
  const std::string clipKey = msf::videoDecodeBucketKey(clipInfo);
  auto checkPolicySw = [&](const char* tag, bool gpuEnabled,
                           const std::vector<msf::VideoDecodeProfile>& buckets,
                           bool legacyKnown, bool legacyPreferHardware, int rc) -> int {
    msf::VideoFingerprintEngine e;
    if (!e.openPersistentCache((d / (std::string(tag) + "_" + token + ".sqlite")).string()))
      return rc;
    e.setAdaptiveDecodeConfig(gpuEnabled, buckets, legacyKnown, legacyPreferHardware);
    msf::VideoFingerprint vf;
    msf::VideoBuildStats st;
    const bool ok = e.build(clip, vf, nullptr, nullptr, &st);
    e.closePersistentCache();
    if (!ok || !sameFingerprint(sw, vf)) { std::cerr << tag << " build/parity failed\n"; return rc + 1; }
    if (st.hwUsed) { std::cerr << tag << " used HW despite policy/profile SW\n"; return rc + 2; }
    printStats(tag, st, vf);
    return 0;
  };
  if (int rc = checkPolicySw("policy_sw", false, {}, false, true, 24)) return rc;
  {
    msf::VideoDecodeProfile swBucket;
    swBucket.key = clipKey; swBucket.measured = true; swBucket.preferHardware = false;
    swBucket.parityOk = true; swBucket.backend = "d3d11va"; swBucket.probeFrames = 5;
    swBucket.probeRuns = 3; swBucket.hwProbeMs = 20.0; swBucket.swProbeMs = 10.0;
    swBucket.hwFps = 100.0; swBucket.swFps = 200.0; swBucket.measuredAt = 123;
    if (int rc = checkPolicySw("profile_sw", true, {swBucket}, false, true, 28)) return rc;
  }
  if (int rc = checkPolicySw("legacy_sw", true, {}, true, false, 32)) return rc;
  // Ineligible tiny/short clip: AUTO must not persist a bucket decision, but
  // actual decoded use must still be recorded for the last-scan stats.
  {
    msf::VideoFingerprintEngine e;
    if (!e.openPersistentCache((d / ("tiny_no_probe_" + token + ".sqlite")).string()))
      return 45;
    e.setAdaptiveDecodeConfig(true, {}, false, true);
    msf::VideoFingerprint vf;
    msf::VideoBuildStats st;
    const bool ok = e.build(clip, vf, nullptr, nullptr, &st);
    auto probes = e.takeDecodeProbeResults();
    auto usage = e.takeDecodeBucketUsage();
    e.closePersistentCache();
    if (!ok || !sameFingerprint(sw, vf)) { std::cerr << "tiny_no_probe build/parity failed\n"; return 46; }
    if (!probes.empty()) { std::cerr << "ineligible clip persisted a probe result\n"; return 47; }
    bool found = false;
    for (const auto& kv : usage) {
      if (kv.first == clipKey) {
        found = kv.second.files == 1 &&
                kv.second.hwFiles == (st.hwUsed ? 1 : 0);
      }
    }
    if (!found) { std::cerr << "actual bucket usage not recorded\n"; return 48; }
    printStats("tiny_no_probe", st, vf);
  }
  std::cout << "video_hw_decode=ok\n";
  return 0;
}
