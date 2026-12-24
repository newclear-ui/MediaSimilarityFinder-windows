// Node C1 Profile Foundation tests.
//
// Covers the C1 contract list: create, save/reload round-trip, exact /
// soft / hard / stale verdicts, missing profile, not_measured-vs-zero,
// atomic write/read, CPU-only environment, malformed/partial INI, and
// initial-estimate delivery. No absolute performance values asserted.
#include "profile.h"
#include "scheduler.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
namespace {
int failures = 0;
void check(bool ok, const char* name) {
  if (ok) return;
  std::cerr << "fail: " << name << "\n";
  ++failures;
}
msf::ProfileIdentity hwIdentity() {
  msf::ProfileIdentity id;
  id.cpuThreads = 16;
  id.gpuName = "NVIDIA GeForce RTX 3080 Ti";
  id.gpuBackend = "CUDA";
  id.appVersion = "0.9.4.9";
  id.engineVersion = "1.5.0";
  return id;
}
msf::PerformanceProfile makeProfile() {
  msf::PerformanceProfile p;
  p.identity = hwIdentity();
  p.confidence = 0.7;
  p.cpuThroughput = {120.0, msf::MeasureState::Measured};
  p.gpuThroughput = {480.0, msf::MeasureState::Measured};
  p.gpuBatchThroughput = {35.0, msf::MeasureState::Measured};
  p.transferBandwidthMBps = {11800.0, msf::MeasureState::Measured};
  // resize/decode/queue stay NotMeasured in C1 (nothing measures).
  return p;
}
std::string tmpIni(const char* name) {
  auto d = std::filesystem::temp_directory_path() / "msf_profile_test";
  std::error_code ec;
  std::filesystem::create_directories(d, ec);
  return (d / name).string();
}
} // namespace
int main() {
  using msf::MeasureState;
  using msf::ProfileMatch;
  using msf::ProfileStore;
  const long long now = (long long)std::time(nullptr);
  // 1. create: fresh profile carries version 1, stable id, NotMeasured gaps.
  {
    ProfileStore s;
    msf::PerformanceProfile p = makeProfile();
    check(p.cpuThroughput.state == MeasureState::NotMeasured ||
          p.cpuThroughput.value == 120.0, "create-fields");
    check(msf::PerformanceProfile::kProfileVersion == 1, "create-version");
    const std::string a = ProfileStore::deriveId(hwIdentity());
    const std::string b = ProfileStore::deriveId(hwIdentity());
    check(a == b && a.size() == 16, "create-id-stable");
    msf::ProfileIdentity other = hwIdentity();
    other.gpuName = "Other GPU";
    check(ProfileStore::deriveId(other) != a, "create-id-differs");
    check(!s.hasProfile(), "create-empty-store");
    (void)p;
  }
  // 2. save -> reload round-trip preserves everything incl. states.
  {
    const std::string path = tmpIni("roundtrip.ini");
    std::error_code ec;
    std::filesystem::remove(path, ec);
    ProfileStore s;
    msf::PerformanceProfile p = makeProfile();
    p.resizeThroughput = {0.0, MeasureState::Measured}; // 0.0 measured != missing
    s.setProfile(p);
    check(s.save(path), "rt-save");
    ProfileStore r;
    check(r.load(path), "rt-load");
    check(r.hasProfile(), "rt-has");
    const auto& q = r.profile();
    check(q.identity.gpuName == "NVIDIA GeForce RTX 3080 Ti", "rt-identity");
    check(q.confidence == 0.7, "rt-confidence");
    check(q.cpuThroughput.value == 120.0 && q.cpuThroughput.state == MeasureState::Measured, "rt-cpu");
    check(q.gpuBatchThroughput.value == 35.0 && q.gpuBatchThroughput.state == MeasureState::Measured, "rt-batch");
    check(q.transferBandwidthMBps.value == 11800.0 &&
          q.transferBandwidthMBps.state == MeasureState::Measured, "rt-bandwidth");
    check(q.decodeThroughput.state == MeasureState::NotMeasured, "rt-gap");
    check(q.resizeThroughput.value == 0.0 && q.resizeThroughput.state == MeasureState::Measured, "rt-zero-measured");
    check(!q.id.empty(), "rt-id");
    check(q.createdAt > 0 && q.updatedAt >= q.createdAt, "rt-stamps");
    // 0.9.4.184: additive adaptive video-decode probe section round-trip.
    check(!q.videoDecode.measured, "rt-vd-default-unmeasured");
    p.videoDecode.measured = true;
    p.videoDecode.preferHardware = true;
    p.videoDecode.parityOk = true;
    p.videoDecode.backend = "d3d11va";
    p.videoDecode.probeFrames = 5;
    p.videoDecode.hwProbeMs = 12.5;
    p.videoDecode.swProbeMs = 48.0;
    p.videoDecode.hwFps = 800.0;
    p.videoDecode.swFps = 210.0;
    p.videoDecode.measuredAt = 123456;
    s.setProfile(p);
    check(s.save(path), "vd-save");
    ProfileStore vr;
    check(vr.load(path), "vd-load");
    const auto& vd = vr.profile().videoDecode;
    check(vd.measured && vd.preferHardware && vd.parityOk && vd.backend == "d3d11va" &&
          vd.probeFrames == 5 && vd.hwProbeMs == 12.5 && vd.swProbeMs == 48.0 &&
          vd.hwFps == 800.0 && vd.swFps == 210.0 && vd.measuredAt == 123456, "vd-roundtrip");
    check(msf::videoDecodeProfileUsable(vd), "vd-usable-hw");
    msf::VideoDecodeProfile bad = vd;
    bad.parityOk = false;
    check(!msf::videoDecodeProfileUsable(bad), "vd-hw-parity-required");
    bad.measured = false;
    check(!msf::videoDecodeProfileUsable(bad), "vd-unmeasured-unusable");
    // 0.9.4.185: per-type bucket policy + last-scan actual-use round-trip.
    msf::VideoDecodeProfile b1;
    b1.key = "h264_hd"; b1.measured = true; b1.preferHardware = true; b1.parityOk = true;
    b1.backend = "d3d11va"; b1.probeFrames = 5; b1.probeRuns = 3;
    b1.hwProbeMs = 11.0; b1.swProbeMs = 30.0; b1.hwFps = 900.0; b1.swFps = 330.0;
    b1.measuredAt = 222222;
    b1.lastScanFiles = 12; b1.lastScanHwFiles = 10; b1.lastScanHwFallbacks = 1;
    b1.lastScanHwDecodeMs = 150.5; b1.lastScanSwDecodeMs = 40.25;
    msf::VideoDecodeProfile b2;
    b2.key = "hevc_uhd_10"; b2.measured = true; b2.preferHardware = false; b2.parityOk = false;
    b2.backend = "d3d11va"; b2.probeFrames = 5; b2.probeRuns = 3;
    b2.hwProbeMs = 90.0; b2.swProbeMs = 60.0; b2.hwFps = 55.0; b2.swFps = 83.0;
    b2.measuredAt = 333333;
    b2.lastScanFiles = 3; b2.lastScanHwFiles = 0; b2.lastScanHwFallbacks = 0;
    b2.lastScanHwDecodeMs = 0.0; b2.lastScanSwDecodeMs = 12.5;
    p.videoDecodeBuckets = {b1, b2};
    s.setProfile(p);
    check(s.save(path), "vdb-save");
    ProfileStore vbr;
    check(vbr.load(path), "vdb-load");
    const auto& bs = vbr.profile().videoDecodeBuckets;
    check(bs.size() == 2, "vdb-count");
    if (bs.size() == 2) {
      check(bs[0].key == "h264_hd" && bs[0].measured && bs[0].preferHardware && bs[0].parityOk &&
            bs[0].probeFrames == 5 && bs[0].probeRuns == 3 && bs[0].backend == "d3d11va" &&
            bs[0].hwProbeMs == 11.0 && bs[0].swProbeMs == 30.0 &&
            bs[0].hwFps == 900.0 && bs[0].swFps == 330.0 && bs[0].measuredAt == 222222 &&
            bs[0].lastScanFiles == 12 && bs[0].lastScanHwFiles == 10 &&
            bs[0].lastScanHwFallbacks == 1 && bs[0].lastScanHwDecodeMs == 150.5 &&
            bs[0].lastScanSwDecodeMs == 40.25, "vdb-roundtrip-0");
      check(bs[1].key == "hevc_uhd_10" && bs[1].measured && !bs[1].preferHardware &&
            !bs[1].parityOk && bs[1].lastScanFiles == 3 && bs[1].lastScanSwDecodeMs == 12.5, "vdb-roundtrip-1");
      check(msf::videoDecodeBucketUsable(bs[0]), "vdb-usable-hw");
      check(msf::videoDecodeBucketUsable(bs[1]), "vdb-usable-sw-parity-optional");
      msf::VideoDecodeProfile badb = bs[0];
      badb.parityOk = false;
      check(!msf::videoDecodeBucketUsable(badb), "vdb-hw-parity-required");
      badb.key.clear();
      check(!msf::videoDecodeBucketUsable(badb), "vdb-key-required");
    }
  }
  // 3. exact identity reuse.
  {
    const std::string path = tmpIni("exact.ini");
    std::error_code ec;
    std::filesystem::remove(path, ec);
    ProfileStore s;
    s.setProfile(makeProfile());
    check(s.save(path), "exact-save");
    ProfileStore r;
    check(r.load(path), "exact-load");
    check(r.classify(hwIdentity(), -1, now) == ProfileMatch::Exact, "exact-verdict");
    const auto e = r.initialEstimate(hwIdentity(), -1, now);
    check(e.cpuKnown && e.gpuKnown && e.cpu == 120.0 && e.gpu == 480.0, "exact-estimate");
  }
  // 4. soft mismatch: app version drift reuses flagged.
  {
    ProfileStore s;
    s.setProfile(makeProfile());
    msf::ProfileIdentity cur = hwIdentity();
    cur.appVersion = "0.9.5.0";
    check(s.classify(cur, -1, now) == ProfileMatch::Soft, "soft-verdict");
    const auto e = s.initialEstimate(cur, -1, now);
    check(e.cpuKnown && e.gpuKnown, "soft-usable");
  }
  // 5. hard mismatch: different GPU is never silently reused.
  {
    ProfileStore s;
    s.setProfile(makeProfile());
    msf::ProfileIdentity cur = hwIdentity();
    cur.gpuName = "Other GPU";
    check(s.classify(cur, -1, now) == ProfileMatch::Hard, "hard-verdict");
    const auto e = s.initialEstimate(cur, -1, now);
    check(!e.cpuKnown && !e.gpuKnown, "hard-unusable");
    // GPU vanished entirely is also hard.
    cur.gpuName.clear();
    cur.gpuBackend = "CPU";
    check(s.classify(cur, -1, now) == ProfileMatch::Hard, "hard-vanished");
  }
  // 6. stale: explicit maxAge only (C1 sets no default policy).
  {
    ProfileStore s;
    msf::PerformanceProfile p = makeProfile();
    p.updatedAt = now - 31 * 86400LL;
    s.setProfile(p);
    check(s.classify(hwIdentity(), 30, now) == ProfileMatch::Stale, "stale-verdict");
    check(s.classify(hwIdentity(), -1, now) == ProfileMatch::Exact, "stale-never-by-default");
    const auto e = s.initialEstimate(hwIdentity(), 30, now);
    check(!e.cpuKnown, "stale-unusable");
  }
  // 7. missing profile.
  {
    ProfileStore s;
    check(!s.load(tmpIni("does-not-exist-zzz.ini")), "missing-load");
    check(s.classify(hwIdentity(), -1, now) == ProfileMatch::Missing, "missing-verdict");
    const auto e = s.initialEstimate(hwIdentity(), -1, now);
    check(!e.cpuKnown && !e.gpuKnown, "missing-unusable");
  }
  // 8. not_measured is not zero (covered in 2: rt-gap, rt-zero-measured).
  {
    msf::PerformanceProfile p;
    check(p.queueLatencyMs.state == MeasureState::NotMeasured, "nm-default");
    check(p.queueLatencyMs.value == 0, "nm-zero-value-but-state-rules");
  }
  // 9. atomic write/read: reload equals, no tmp leftovers.
  {
    const std::string path = tmpIni("atomic.ini");
    std::error_code ec;
    std::filesystem::remove(path, ec);
    ProfileStore s;
    s.setProfile(makeProfile());
    check(s.save(path), "atomic-save");
    ProfileStore r;
    check(r.load(path), "atomic-reload");
    check(r.profile().id == s.profile().id, "atomic-id");
    bool leftover = false;
    const auto dir = std::filesystem::path(path).parent_path();
    for (const auto& e2 : std::filesystem::directory_iterator(dir, ec)) {
      if (e2.path().string().find("atomic.ini.tmp.") != std::string::npos) leftover = true;
    }
    check(!leftover, "atomic-no-tmp");
  }
  // 10. CPU-only environment: exact match, but never a pair estimate.
  {
    ProfileStore s;
    msf::PerformanceProfile p;
    msf::ProfileIdentity cpuOnly;
    cpuOnly.cpuThreads = 8;
    cpuOnly.gpuBackend = "CPU";
    cpuOnly.appVersion = "0.9.4.9";
    cpuOnly.engineVersion = "1.5.0";
    p.identity = cpuOnly;
    p.confidence = 0.5;
    p.cpuThroughput = {90.0, MeasureState::Measured};
    s.setProfile(p);
    check(s.classify(cpuOnly, -1, now) == ProfileMatch::Exact, "cpuonly-exact");
    const auto e = s.initialEstimate(cpuOnly, -1, now);
    check(!e.cpuKnown && !e.gpuKnown, "cpuonly-no-pair");
    // ... and a GPU profile is hard-mismatched here, not reused.
    ProfileStore g;
    g.setProfile(makeProfile());
    check(g.classify(cpuOnly, -1, now) == ProfileMatch::Hard, "cpuonly-gpu-hard");
  }
  // 11. malformed rejects; partial loads with defaults.
  {
    const std::string bad = tmpIni("bad.ini");
    {
      std::ofstream f(bad, std::ios::binary | std::ios::trunc);
      f << "[profile]\nthis line has no equals\n";
    }
    ProfileStore s;
    check(!s.load(bad), "malformed-reject");
    const std::string part = tmpIni("part.ini");
    {
      std::ofstream f(part, std::ios::binary | std::ios::trunc);
      f << "[profile]\nversion=1\nid=abc\n";
    }
    ProfileStore s2;
    check(s2.load(part), "partial-load");
    check(s2.profile().confidence == 0, "partial-default");
    check(s2.profile().cpuThroughput.state == MeasureState::NotMeasured, "partial-metric");
    check(s2.classify(hwIdentity(), -1, now) != ProfileMatch::Exact, "partial-no-exact");
  }
  // 12. scheduler delivery: usable estimate drives profile_baseline reason.
  {
    ProfileStore s;
    s.setProfile(makeProfile());
    const auto e = s.initialEstimate(hwIdentity(), -1, now);
    check(e.cpuKnown && e.gpuKnown, "delivery-usable");
    msf::CpuGpuScheduler sched;
    msf::SchedulerHardware hw;
    hw.cpuThreads = 16; hw.gpuEnabled = true;
    hw.gpuAvailable = true; hw.gpuComputeUnits = 80; hw.backendName = "CUDA";
    hw.profileBaselineKnown = true;
    hw.profileBaselineCpu = e.cpu; hw.profileBaselineGpu = e.gpu;
    const auto d = sched.decide(hw);
    check(d.reason == "profile_baseline", "delivery-reason");
    check(d.gpuUsed && d.backend == "CUDA", "delivery-meta");
  }
  // C4.1: default stale age and GPU OFF -> ON metric-gap lifecycle.
  { ProfileStore stale; auto p=makeProfile(); p.updatedAt=now-31LL*86400LL; stale.setProfile(p); check(stale.classify(hwIdentity(),msf::PerformanceProfile::kDefaultMaxAgeDays,now)==ProfileMatch::Stale,"c41-default-stale"); check(stale.classify(hwIdentity(),-1,now)==ProfileMatch::Exact,"c41-never-stale-diagnostic"); p.gpuThroughput={0.0,MeasureState::NotMeasured}; check(!profileNeedsCalibration(p,false,true),"c41-gpu-off-no-gap"); check(profileNeedsCalibration(p,true,true),"c41-gpu-on-gap"); p.gpuThroughput={480.0,MeasureState::Measured}; check(!profileNeedsCalibration(p,true,true),"c41-gpu-on-complete"); }
  // 13. [lastUpdate] round-trip; absent section stays absent.
  {
    const std::string path = tmpIni("lastupdate.ini");
    std::error_code ec;
    std::filesystem::remove(path, ec);
    ProfileStore s;
    msf::PerformanceProfile p = makeProfile();
    check(!p.lastUpdate.present, "lu-absent-default");
    s.setProfile(p);
    check(s.save(path), "lu-save-absent");
    ProfileStore r;
    check(r.load(path), "lu-load-absent");
    check(!r.profile().lastUpdate.present, "lu-stays-absent");
    msf::PerformanceProfile q = r.profile();
    q.lastUpdate = {"recalibration_consistent", q.id.empty() ? "x" : q.id, 0.7, 0.8, true};
    const std::string qid = q.id;
    ProfileStore w;
    w.setProfile(q);
    check(w.save(path), "lu-save-present");
    ProfileStore r2;
    check(r2.load(path), "lu-load-present");
    const auto& lu = r2.profile().lastUpdate;
    check(lu.present && lu.reason == "recalibration_consistent", "lu-values");
    check(lu.oldProfileId == qid && lu.oldConfidence == 0.7 && lu.newConfidence == 0.8, "lu-conf");
  }
  if (failures) {
    std::cerr << "profile failures=" << failures << "\n";
    return 1;
  }
  std::cout << "profile=ok\n";
  return 0;
}
