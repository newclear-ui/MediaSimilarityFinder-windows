# Current State

> The one-page summary a new session reads **first**. Keep it within 80 lines.
> This document is a summary/index; the **originals of verdicts and figures are the linked documents**.

- Updated: 2026-12-25
- Version: **0.9.4.188**
- engine **1.5.2** / cache format **11** (source: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (source: `src/database.h`, `docs/llms.txt`)
- CPU CTest **146/146**, GPU CTest **147/147**
- CI(GitHub Actions): CPU/CUDA workflows are `workflow_dispatch`-only; last executed run was 0.9.4.174 (145 each, green). Current 0.9.4.188 is verified by local CPU/GPU CTest (evidence: `BUILD_STATUS.md`, `docs/build-history/0.9.4.174.en.md` §7)

## Current work

- **0.9.4.187**: G2 exact sparse 4K H.264/HEVC/AV1 parity/fallback proof — generated 4K clips (30 fps 4 s: H.264 8-bit keyint30 B3 ref4, HEVC 10-bit open-GOP, AV1 10-bit SVT-AV1) reach 100% executor exact-sparse vs sequential parity on 96x96/32x32 pixels and timestamps (HW-first/SW 12/12, 5 targets, zero landing/seek errors); in the fingerprint engine and real `MediaSearchEngine::scan`, H.264 sparse-candidate fingerprints are identical (accepted, 5 seeks), HEVC/AV1 take explicit conservative-gate fallback (`HEVCFallback`/`SparseUnsupported`) with identical fingerprints, and default `off`/adaptive stay sequential-identical; benchmark JSON sampling telemetry exposes the reason counts. Added CTest `video_sparse_4k_test` (149 checks, SKIP 77 without software encoders); planner selfcheck 36 checks; existing 219 (219 analyzed / 0 failed, 169 candidates / 132 groups, all fingerprint fields diff 0) and 1,000 sets remain field-identical. Default `ExactnessPolicy::RefuseAll`/sequential and HEVC/AV1 gate stay unchanged pending Gate review (no automatic promotion); engine/DB/schema/cache/verdicts/performance unchanged
- **0.9.4.188**: verification/rule alignment — `video_sparse_4k_test` now checks `-encoders` across every FFmpeg candidate on PATH and selects one with libx264/libx265/AV1 encoders (the reduced vcpkg FFmpeg from canonical builds is skipped, so the G2 149 checks actually run). Added an encoder-capable FFmpeg setup step to CPU/CUDA CI and updated the CUDA workflow to `build_windows_gpu.ps1`/`build-windows-gpu` with a version-based artifact. Rewrote `package_portable.ps1` (default `build-windows-gpu`, `D:\Temp\OpenCodeWork` staging outside `src_unpacked`, no direct deletion, `safe_remove.ps1` five-archive rotation) and switched `backup_src.ps1` rotation to `safe_remove.ps1`. Added vcpkg-version and user-doc cache-version checks to `check_docs.ps1`, aligned `AGENTS.md` backup count to five, and cleaned docs drift in a separate `docs:` commit (`ea2df4f`). Engine/DB/schema/cache/verdicts unchanged. CPU 146/146 (wall 336.158 s), GPU 147/147 (wall 353.145 s), G2 test 149 checks PASS under canonical PATH, 4 binaries 0.9.4.188
- Process split **P1-P4 complete**, G4/G6 verified (.111)
- **0.9.4.185**: per-type adaptive video decode (codec/resolution buckets + actual use) — metadata pre-scan classifies pending videos after walk; each unknown bucket gets one eligible representative (duration ≥8 s, short side ≥360 px) probed before any worker with 3 alternating HW/SW runs over ≤4 s (median, exact 96/32 parity, HW ≥5% faster; explicit SW when HW never ran); stored in additive `[videoDecodeBuckets]`, reused without re-probe, re-learned on CPU/GPU/driver identity mismatch; completed scans record per-type files/HW files/HW·SW decode ms; tiny/short files never decide policy; explicit `MSF_VIDEO_HW`/GPU-off behavior retained. Historical 219 cold parity fully identical (all fields / 132 matches / TP 132 / FP 0 / scores diff 0; 6 buckets: 52 H.264 files HW, 167 MPEG-4 files SW); cold wall 369.073 s vs `.184` 342.099 s (+7.885%, includes ~8.4 s one-time pre-scan/probe; single run, no speedup claim). 1,000 cold parity identical vs `.182` (999 fingerprints/fields diff 0, 135 candidates / 0 groups / same `f0332.mp4` failure; 3 H.264 buckets all HW), wall 981.356 s (+5.329% vs `.182`, includes ~20.6 s one-time pre-scan/probe; single run, no speedup claim). Engine/DB/schema/cache/verdicts unchanged
- **0.9.4.184**: adaptive D3D11VA/SW video decode (AUTO + profile INI) — additive `[videoDecode]` profile result and scan-level HW/SW probe on the first uncached video (up to 8 s, parity required, HW ≥5% faster), profile reuse skips re-probing, `gpuEnabled=false` forces SW, explicit `MSF_VIDEO_HW` overrides retained. Historical 219 cold 343.644→342.099 s (−0.45%, single-run variation; all fields / 132 matches / scores identical, probe HW 3.06× faster); 1,000 cold 931.702→917.062 s (−1.57%, single-run variation; 999 fingerprints / 135 candidates / 0 groups / same `f0332.mp4` failure, probe HW 1.60× faster). Default D3D11VA/LegacyV3, engine/DB/schema/cache/verdicts unchanged. Integrated/slow-GPU validation pending
- **0.9.4.183**: exact sparse/sample-only candidate validation (opt-in `MSF_VIDEO_SAMPLING=sparse-candidate`) — repaired executor timestamp, EOF flush/drain, endpoint tolerance, and landing retry from the previous keyframe. 1,000-sample 931.702→410.044 s (2.272×, fingerprints / 135 candidates / 0 groups / same failure identical), historical 219-sample 343.644→86.241 s (3.985×, decoded frames 12.20× fewer, 132 matches/scores fully identical). Default remains RefuseAll/sequential; `.182` added to permanent archive (174·181·182)
- **CI reproducibility**: pinned vcpkg baseline, dav1d patch, binary caches; the five environment-dependent tests are no longer excluded and decide for themselves (SKIP exit 77); workflows are manual `workflow_dispatch`

## Continuation (next 3)

1. Run and record the real-Windows acceptance items (LocalDumps+PDB, full user-dataset rescan, Test Mode toggle/scratch isolation, preview/selection, Tiles/ListMode, large-dataset traversal) — procedure: `docs/architecture/product-acceptance-runbook.en.md`
2. **(G2 follow-up)** Request the separate Gate/policy review for the exact sparse 4K H.264/HEVC/AV1 parity/fallback proof — default stays `ExactnessPolicy::RefuseAll`/sequential; use 5-run cold statistics as the acceptance gate for performance changes
3. Re-confirm the final Search/Index/Comparison acceptance

## Blockers

- **Real Windows acceptance** not finished
- **Adaptive decode AUTO**: `.185` per-type buckets implemented/validated on RTX 3080 Ti; actual integrated/slow-GPU hardware validation **DEFERRED (2026-12-21 user, no additional GPU)** — code improvements can continue
- **Sparse production** stays on `ExactnessPolicy::RefuseAll`/sequential by default; 0.9.4.187 G2 4K H.264/HEVC/AV1 parity/fallback proof is complete (100% executor parity, explicit HEVC/AV1 fallback, 219/1,000 field-identical) but default adoption remains pending a separate Gate/policy review
- **F-1 CONDITIONAL**: NVDEC production adoption **NO**
- GPU MAX share boost: documented gap

## Node / verdict summary

| Area | State |
|---|---|
| A / B / C / D / I | CLOSED / COMPLETE |
| E | CLOSED / NOT ACCEPTED at closure (sparse exactness unproven, RefuseAll retained; .187 G2 proof complete, separate Gate/policy review pending) |
| F-1 | CONDITIONAL (NVDEC production NO) |
| S0–S3 | CLOSED |
| S4 | CLOSED (functional acceptance .112 + product acceptance) |
| S5 | NOT CLOSED (XMP-REAL-001 partial measurement) |
| S6 | NOT STARTED / DEFERRED (no measurement run) |
| S7 / S8 | NOT STARTED |

## Invariants (do not break)

- engine **1.5.2** / cache format **11** — record the reason in build-history before changing
- **V1/V2 frozen**; V3 is experimental opt-in, not the default
- Never promote an existing verdict (CLOSED / CONDITIONAL / DEFERRED / NOT ACCEPTED) on your own

## Do not retry (refuted by measurement)

D9b, cache capacity 32, scoring-path duplication, `WICBitmapInterpolationModeFant`, EXIF skip, cache mutex contention, Factory2 fallback, raw OS file-open.
Evidence: the experiment index in `docs/worklog/0.9.4.en.md`.

## New-session reading order

1. **This document** (required)
2. Only the **Active Build Queue section** of `docs/development-progress.en.md` (required)
3. Active node brief — when starting work
4. matrix / roadmap — only when node-level detail is needed
5. build-history / architecture / worklog / version-index — for the task at hand

## References by task

- Running acceptance: `docs/architecture/product-acceptance-runbook.en.md`
- Crash handling: `docs/architecture/crash-response-runbook.en.md`
- Writing/moving documents: `docs/document-naming.en.md`
- Changing source structure: `docs/STRUCTURE.md`
- Experiment records / refuted candidates: the experiment index in `docs/worklog/0.9.4.en.md`

## Do not read at startup (on demand)

- `docs/version-index.md` (77 KB), `docs/worklog/0.9.4.en.md` (50 KB), `docs/development-progress-detail.en.md` (167 KB), `docs/build-history/README.en.md` (117 KB)
- Read them only when a lookup or citation is needed. Do not read them whole at session start.
