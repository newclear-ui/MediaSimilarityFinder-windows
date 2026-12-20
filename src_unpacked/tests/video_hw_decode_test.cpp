// 0.9.4.170 (F-2): hardware decode must produce byte-identical fingerprints
// or cleanly fall back to software. Synthetic textured fixture: build with
// MSF_VIDEO_HW=off (software), hardware (D3D11VA/D3D12VA), and opt-in
// MSF_VIDEO_GPU_SCALE=1 D3D11 VideoProcessor preprocessing; hashes must match
// SW exactly whenever a HW path actually produced the frame.
//
// 0.9.4.177 (P0): stage-split probe mode with argv[1] = existing video path.
// Synthetic fixture: SW/HW/D3D12VA must produce identical fingerprints.
#include "video_fingerprint.h"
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
    if (std::system(gen.c_str()) != 0 || !fs::exists(clip, ec)) {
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

  msf::VideoFingerprint sw, hw, hw12;
  msf::VideoBuildStats sst, hst, h12st;
  if (!build("sw", "off", sw, sst) || sw.hashes.empty()) {
    std::cerr << "sw build failed\n"; return 4;
  }
  printStats("sw", sst, sw);
  if (!build("hw", nullptr, hw, hst)) {
    std::cerr << "hw build failed\n"; return 6;
  }
  printStats("hw", hst, hw);
  if (sw.hashes.size() != hw.hashes.size()) { std::cerr << "kept count differs\n"; return 7; }
  if (!hst.hwUsed) {
    if (!sameFingerprint(sw, hw)) { std::cerr << "sw/sw mismatch\n"; return 8; }
    std::cout << "  [info] hw not engaged; sw determinism pinned\n";
  } else {
    if (!sameFingerprint(sw, hw)) { std::cerr << "hw fingerprint mismatch\n"; return 9; }
    std::cout << "  [ok] hw identical to sw (" << hst.hwBackend << ")\n";
  }

  if (!build("hw12", "d3d12va", hw12, h12st)) {
    std::cerr << "d3d12va build failed\n"; return 12;
  }
  printStats("d3d12", h12st, hw12);
  if (sw.hashes.size() != hw12.hashes.size()) { std::cerr << "d3d12 kept count differs\n"; return 13; }
  if (!h12st.hwUsed) {
    if (!sameFingerprint(sw, hw12)) { std::cerr << "d3d12 sw/sw mismatch\n"; return 14; }
    std::cout << "  [info] d3d12va not engaged; sw determinism pinned\n";
  } else {
    if (!sameFingerprint(sw, hw12)) { std::cerr << "d3d12 hw mismatch\n"; return 15; }
    std::cout << "  [ok] d3d12va identical to sw (" << h12st.hwBackend << ")\n";
  }
  setEnv("MSF_VIDEO_HW", nullptr);
  std::cout << "video_hw_decode=ok\n";
  return 0;
}
