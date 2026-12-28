// End-to-end video duplicate regression: original + exact copy + MPEG-2
// re-encode (+ a total-stranger control), all through MediaSearchEngine::scan()
// i.e. through the full XOR -> CandidateIndex (incl. L1 anchors) ->
// temporal path, not the direct video_similarity() call. Asserts the copy and
// the re-encode are found as matches of the original, and the stranger is not.
// Also asserts the videoStats counters flow through the report.
#include "mainwindow.h"
#include "test_support.h"
#include "scan_worker.h"
#include "media_search_engine.h"
#include <QCoreApplication>
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <iostream>
static bool hasPair(const std::vector<msf::SearchMatch>& ms, const std::string& a, const std::string& b) {
  for (const auto& m : ms)
    if ((m.leftPath == a && m.rightPath == b) || (m.leftPath == b && m.rightPath == a)) return true;
  return false;
}
int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  namespace fs = std::filesystem;
  auto d = testWorkPath("msf_video_e2e");
  std::error_code ec; removeTestPath(d, ec);
  fs::create_directories(d / "media", ec); fs::create_directories(d / "appdir", ec);
  const std::string orig = (d / "media" / "orig.mp4").string();
  const std::string copy = (d / "media" / "copy.mp4").string();
  const std::string reen = (d / "media" / "reencoded.mp4").string();
  const std::string other = (d / "media" / "other.mp4").string();
  // 8s testsrc: long enough for >=7 sampled frames at the scan cadence.
  // Fixtures use only encoders the vcpkg ffmpeg build actually provides
  // (mpeg4 for the sources, mpeg2video for the re-encodes); libx264 is not
  // compiled in, and a different codec is what the re-encode must exercise.
  std::string c1 = "ffmpeg -hide_banner -loglevel error -y -f lavfi -i testsrc=size=160x90:rate=10:duration=8 -c:v mpeg4 -pix_fmt yuv420p \"" + orig + "\"";
  if (runTestCommand(c1.c_str()) != 0) { std::cerr << "video_scan_e2e=skipped (ffmpeg fixture generation failed)\n"; return 77; }
  // Exact byte copy.
  { std::ifstream s(orig, std::ios::binary); std::ofstream t(copy, std::ios::binary); t << s.rdbuf(); }
  if (!fs::exists(copy)) return 1;
  // Re-encode: different codec + scale + heavy quantiser (like the unit test,
  // but this time verified through the whole scan stack incl. L1 anchors).
  std::string c2 = "ffmpeg -hide_banner -loglevel error -y -i \"" + orig + "\" -vf scale=128:72 -c:v mpeg2video -q:v 10 -pix_fmt yuv420p \"" + reen + "\"";
  if (runTestCommand(c2.c_str()) != 0) return 2;
  // Trimmed re-encode: first 3 seconds only. Sequence-level evidence (anchors
  // seeded from a stable stride) must still enumerate it for temporal.
  const std::string trim = (d / "media" / "trim.mp4").string();
  std::string c3 = "ffmpeg -hide_banner -loglevel error -y -i \"" + orig + "\" -t 3 -c:v mpeg2video -q:v 10 -pix_fmt yuv420p \"" + trim + "\"";
  if (runTestCommand(c3.c_str()) != 0) return 2;
  // Total stranger: solid color, no shared content.
  std::string c4 = "ffmpeg -hide_banner -loglevel error -y -f lavfi -i color=c=blue:size=160x90:rate=10:duration=8 -c:v mpeg4 -pix_fmt yuv420p \"" + other + "\"";
  if (runTestCommand(c4.c_str()) != 0) return 2;
  const std::string root = (d / "media").string(), ad = (d / "appdir").string();
  ScanWorker w(QString::fromStdString(root), QString::fromStdString(ad),
               8, 50, 50, false, false, true);
  w.run();
  // 0.9.4.180 (P2 profiling): the real video scan path must populate the
  // additive build split and expose the headless stage summary.
  {
    const std::string tj = w.scanEngine().telemetryJson();
    for (const char* key : {"openMs", "derive32Ms", "fingerprintMs", "selectMs",
                            "phashWallMs", "cropMs", "cacheLoadMs", "cacheSaveMs", "persistMs"}) {
      if (tj.find(std::string("\"") + key + "\":") == std::string::npos) return 20;
    }
    if (tj.find("\"persistMsState\":\"measured\"") == std::string::npos) return 21;
    const std::string ss = w.scanEngine().stageSummary();
    if (ss.rfind("stages ", 0) != 0 || ss.find("videoFingerprintMs=") == std::string::npos) return 22;
  }
  const auto pending = w.takePending();
  const std::vector<std::string> files = {orig, copy, reen, trim, other};
  std::vector<msf::SearchMatch> ms;
  for (const auto& m : pending) ms.push_back({m.left.toStdString(), m.right.toStdString(), m.percent});
  auto fail = [&](const char* what) { std::cerr << what << " streamed=" << ms.size() << "\n"; return 10; };
  if (!hasPair(ms, orig, copy)) return fail("exact copy missed");
  if (!hasPair(ms, orig, reen)) return fail("re-encode missed");
  if (hasPair(ms, orig, other)) return fail("stranger false positive");
  // Trim is time-alignment territory (DTW may or may not pass threshold, and
  // the duration gate may legitimately exclude it): do not hard-assert, but do
  // report whether it surfaced, so a future stricter gate stays observable.
  std::cout << "trim_surfaced=" << (hasPair(ms, orig, trim) ? 1 : 0) << "\n";
  // Fresh handle must quick-load the found pairs (resume path).
  msf::MediaSearchEngine e2;
  if (!e2.openIndexForRoot(root, ad)) return 3;
  const auto stored = e2.loadMatches();
  e2.close();
  if (!hasPair(stored, orig, copy) || !hasPair(stored, orig, reen)) { std::cerr << "stored=" << stored.size() << "\n"; return 4; }

  // 0.9.4.197: forced partial-fingerprint files are persisted in the index
  // meta and included in detailed-log telemetry across unchanged rescans.
  {
    const fs::path pd = d / "partial";
    fs::create_directories(pd / "media", ec);
    fs::create_directories(pd / "appdir", ec);
    const std::string full = (pd / "full.mp4").string();
    const std::string part = (pd / "media" / "partial.mp4").string();
    const std::string c5 = std::string("ffmpeg -hide_banner -loglevel error -y -f lavfi"
        " -i testsrc=size=160x90:rate=10:duration=8 -c:v mpeg4 -pix_fmt yuv420p"
        " -movflags +faststart \"") + full + "\"";
    if (runTestCommand(c5.c_str()) != 0) return 2;
    {
      std::ifstream in(full, std::ios::binary);
      std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      if (bytes.size() < 1024) return 2;
      std::ofstream out(part, std::ios::binary);
      out.write(bytes.data(), (std::streamsize)(bytes.size() * 3 / 4));
    }
    const std::string proot = (pd / "media").string(), pad = (pd / "appdir").string();
#ifdef _WIN32
    _putenv_s("MSF_VIDEO_FORCE_INCOMPLETE", "1");
#else
    setenv("MSF_VIDEO_FORCE_INCOMPLETE", "1", 1);
#endif
    {
      ScanWorker pw(QString::fromStdString(proot), QString::fromStdString(pad),
                    8, 50, 50, false, false, true);
      pw.run();
      const std::string ptj = pw.scanEngine().telemetryJson();
      if (ptj.find("\"forcedPartialFiles\"") == std::string::npos ||
          ptj.find("partial.mp4") == std::string::npos) return 23;
    }
#ifdef _WIN32
    _putenv_s("MSF_VIDEO_FORCE_INCOMPLETE", "");
#else
    unsetenv("MSF_VIDEO_FORCE_INCOMPLETE");
#endif
    {
      // Unchanged rescan with force mode off: the persisted marker must still
      // list the partial file in the end-of-scan report.
      ScanWorker pw2(QString::fromStdString(proot), QString::fromStdString(pad),
                     8, 50, 50, false, false, true);
      pw2.run();
      const std::string ptj2 = pw2.scanEngine().telemetryJson();
      if (ptj2.find("\"forcedPartialFiles\"") == std::string::npos ||
          ptj2.find("partial.mp4") == std::string::npos) return 24;
    }
  }
  // 0.9.4.201: per-scan recovery flag (no env mutation) + brokenFilesFound.
  {
    const fs::path rd = d / "recover";
    fs::create_directories(rd / "media", ec);
    fs::create_directories(rd / "appdir", ec);
    const std::string full = (rd / "full.mp4").string();
    const std::string part = (rd / "media" / "partial.mp4").string();
    const std::string cmd = std::string("ffmpeg -hide_banner -loglevel error -y -f lavfi"
        " -i testsrc=size=160x90:rate=10:duration=8 -c:v mpeg4 -pix_fmt yuv420p"
        " -movflags +faststart \"") + full + "\"";
    if (runTestCommand(cmd.c_str()) != 0) return 2;
    {
      std::ifstream in(full, std::ios::binary);
      std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      if (bytes.size() < 1024) return 2;
      std::ofstream out(part, std::ios::binary);
      out.write(bytes.data(), (std::streamsize)(bytes.size() * 3 / 4));
    }
    const std::string rroot = (rd / "media").string(), rad = (rd / "appdir").string();
    QStringList strictImgs, strictVids;
    {
      ScanWorker sw(QString::fromStdString(rroot), QString::fromStdString(rad),
                    8, 50, 50, false, false, true);
      QObject::connect(&sw, &ScanWorker::brokenFilesFound,
                       [&](QStringList i, QStringList v) { strictImgs = i; strictVids = v; });
      sw.run();
      if (strictVids.size() != 1 || !strictVids[0].contains("partial.mp4")) return 25;
      if (sw.scanEngine().telemetryJson().find("\"failedFiles\"") == std::string::npos) return 26;
    }
    {
      ScanWorker rw(QString::fromStdString(rroot), QString::fromStdString(rad),
                    8, 50, 50, false, false, true);
      rw.setRecoverBroken(true);
      QStringList recImgs, recVids;
      QObject::connect(&rw, &ScanWorker::brokenFilesFound,
                       [&](QStringList i, QStringList v) { recImgs = i; recVids = v; });
      rw.run();
      const std::string rtj = rw.scanEngine().telemetryJson();
      if (rtj.find("\"forcedPartialFiles\"") == std::string::npos ||
          rtj.find("partial.mp4") == std::string::npos) return 27;
      if (!recImgs.isEmpty() || !recVids.isEmpty()) return 28;
    }
  }
  removeTestPath(d, ec);
  std::cout << "video_scan_e2e=ok streamed=" << ms.size() << " stored=" << stored.size() << "\n";
  return 0;
}
