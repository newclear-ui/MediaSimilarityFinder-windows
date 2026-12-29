# Current State

> The one-page summary a new session reads **first**. Keep it within 80 lines.
> This document is a summary/index; the **originals of verdicts and figures are the linked documents**.

- Updated: 2026-12-29
- Version: **0.9.4.202**
- engine **1.5.2** / cache format **11** (source: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (source: `src/database.h`, `docs/llms.txt`)
- CPU CTest **146/146**, GPU CTest **147/147**
- CI(GitHub Actions): CPU/CUDA workflows are `workflow_dispatch`-only; last executed run was 0.9.4.174 (145 each, green). Current 0.9.4.198 is verified by local CPU/GPU CTest (evidence: `BUILD_STATUS.md`, `docs/build-history/0.9.4.174.en.md` §7)

## Current work

- **0.9.4.202**: unified app/backend icon — `resources/backend.ico` and `resources/backend-icon-256.png` made byte-identical to `app.ico`/`app-icon-256.png` (SHA-256 equal); existing `IDI_APPICON`/`IDI_BACKENDICON` RC wiring keeps GUI/Backend Release executables embedding the same icon for Explorer/Task Manager, matching the window/taskbar (`:/icons/app.ico`) and tray icons; `ui_usability_test` adds ICO/PNG pair byte-equality checks (87 → 89 checks); `portable-release/` refreshed from `.202` stage (Index/settings preserved). No new art (`.201` concept review retained); engine/DB/schema/cache/verdicts/default strict policy unchanged; no speedup claim. See `docs/build-history/0.9.4.202.en.md`
- **0.9.4.201**: broken image/video recovery option and dialog — Settings > General `ui/recoverBroken` checkbox (`recoverBrokenBox`, default ON), non-blocking recommendation dialog (`recoveryDialog`: failed-file list, Skip/Recover) when failed files remain; `SearchReport` exposes failed image/video paths and `brokenFilesFound` reaches the GUI via worker/session/IPC (`BROKEN_FILES`); recovery scan re-queues settled `analysis_failed` rows, videos use per-instance forced partial fingerprints (no env mutation), images use tolerant FFmpeg first-frame fallback after WIC/PGM; `recoveryDone` result, no self-reprompt, originals untouched. Tray icon now uses `app.ico`; local `portable-release/` refreshed from `.201` portable stage; icon concept review keeps the indigo rounded-square candidate and recommends adding a video/film-strip cue plus duplicate/compare motif later. `ui_usability_test` 73 → 87 checks; CPU 146/146, GPU 147/147; engine/DB/schema/cache/verdicts/default strict policy unchanged; no speedup claim. See `docs/build-history/0.9.4.201.en.md`
- **0.9.4.200**: Modern UI round 2 — flat QPainter vector icon set (`gui/icons.h`: Play/Pause/Stop/Eye/FolderOpen/ShieldCheck/FileText/Flask/Sliders/HelpCircle/Grid/List) replaces emoji/glyph controls in Modern (Classic clears icons and restores the original glyph/emoji labels); refreshed modern app/backend icons (`app.ico`/`app-icon-256.png`, `backend.ico`/`backend-icon-256.png`) and 12px `check.png`/`chevron-down.png`; toolbar regrouped (Start/Pause/Stop | Detailed Logs/Search Log | resource/settings) with explicit 4–8px gaps/separators so Start is no longer adjacent to Detailed Logs; `:focus` rules are border-only, Monitor ON keeps a solid green fill and Test Mode ON solid indigo across hover/pressed/focus, Search Log ready state is an outlined action (not a filled purple pill); status-bar emoji removed in Modern. Retains `.199` Phase 1 accessibility pass (tokens, tonal inactive selection >=4.5:1, accessible names, tabular numerals) and Classic unchanged/both selectable. `ui_usability_test` 51 -> 73 checks; CPU 146/146, GPU 147/147; engine/DB/schema/cache/verdicts unchanged. See `docs/build-history/0.9.4.200.en.md`
- **0.9.4.188**: verification/rule alignment — `video_sparse_4k_test` now checks `-encoders` across every FFmpeg candidate on PATH and selects one with libx264/libx265/AV1 encoders (the reduced vcpkg FFmpeg from canonical builds is skipped, so the G2 149 checks actually run). Added an encoder-capable FFmpeg setup step to CPU/CUDA CI and updated the CUDA workflow to `build_windows_gpu.ps1`/`build-windows-gpu` with a version-based artifact. Rewrote `package_portable.ps1` (default `build-windows-gpu`, `D:\Temp\OpenCodeWork` staging outside `src_unpacked`, no direct deletion, `safe_remove.ps1` five-archive rotation) and switched `backup_src.ps1` rotation to `safe_remove.ps1`. Added vcpkg-version and user-doc cache-version checks to `check_docs.ps1`, aligned `AGENTS.md` backup count to five, and cleaned docs drift in a separate `docs:` commit (`ea2df4f`). Engine/DB/schema/cache/verdicts unchanged. CPU 146/146 (wall 336.158 s), GPU 147/147 (wall 353.145 s), G2 test 149 checks PASS under canonical PATH, 4 binaries 0.9.4.188
- Process split **P1-P4 complete**, G4/G6 verified (.111)
- **0.9.4.185**: per-type adaptive video decode (codec/resolution buckets + actual use) — metadata pre-scan classifies pending videos after walk; each unknown bucket gets one eligible representative (duration ≥8 s, short side ≥360 px) probed before any worker with 3 alternating HW/SW runs over ≤4 s (median, exact 96/32 parity, HW ≥5% faster; explicit SW when HW never ran); stored in additive `[videoDecodeBuckets]`, reused without re-probe, re-learned on CPU/GPU/driver identity mismatch; completed scans record per-type files/HW files/HW·SW decode ms; tiny/short files never decide policy; explicit `MSF_VIDEO_HW`/GPU-off behavior retained. Historical 219 cold parity fully identical (all fields / 132 matches / TP 132 / FP 0 / scores diff 0; 6 buckets: 52 H.264 files HW, 167 MPEG-4 files SW); cold wall 369.073 s vs `.184` 342.099 s (+7.885%, includes ~8.4 s one-time pre-scan/probe; single run, no speedup claim). 1,000 cold parity identical vs `.182` (999 fingerprints/fields diff 0, 135 candidates / 0 groups / same `f0332.mp4` failure; 3 H.264 buckets all HW), wall 981.356 s (+5.329% vs `.182`, includes ~20.6 s one-time pre-scan/probe; single run, no speedup claim). Engine/DB/schema/cache/verdicts unchanged
- **0.9.4.184**: adaptive D3D11VA/SW video decode (AUTO + profile INI) — additive `[videoDecode]` profile result and scan-level HW/SW probe on the first uncached video (up to 8 s, parity required, HW ≥5% faster), profile reuse skips re-probing, `gpuEnabled=false` forces SW, explicit `MSF_VIDEO_HW` overrides retained. Historical 219 cold 343.644→342.099 s (−0.45%, single-run variation; all fields / 132 matches / scores identical, probe HW 3.06× faster); 1,000 cold 931.702→917.062 s (−1.57%, single-run variation; 999 fingerprints / 135 candidates / 0 groups / same `f0332.mp4` failure, probe HW 1.60× faster). Default D3D11VA/LegacyV3, engine/DB/schema/cache/verdicts unchanged. Integrated/slow-GPU validation pending
- **CI reproducibility**: pinned vcpkg baseline, dav1d patch, binary caches; the five environment-dependent tests are no longer excluded and decide for themselves (SKIP exit 77); workflows are manual `workflow_dispatch`

## Continuation (next 3)

1. Finish real-Windows acceptance — automated+data PASS: PDB pairing, LocalDumps, Test Mode toggle/scratch isolation, preview/selection, Tiles/ListMode; images-only rescan PASS; **full user-dataset baseline rescan PASS** (exit 0, 98,963,379 ms = 27h29m; scanned 280,120 / analyzed 98,225 / failed 284; 94,234 new videos; reusable baseline `D:\Temp\OpenCodeWork\msf_user_index_full_193\app\Index\825f6e53bf5cd543397e7b6c45258edd` + `baseline_manifest.sha256`); **`.ts`→`.mp4` rename (334; 1 collision `video_ts.mp4`) + video-scope incremental rescan PASS** (exit 0, 1,838,858.922 ms = 30m39s; scanned 97,577 / analyzed 336 / failed 6; 8 extra new videos also indexed; baseline refreshed/checksummed); **`.194` failed-video retry recovered 189/291** (102 remained: 100 truncated/inconsistent-timestamp + 2 unreadable; baseline 280,462 rows/97,475 video fingerprints/102 failed/15,294 matches); **`.195` failure retry recovered 79/102** (23 remained: 4 duration-inconsistent + 17 truncated/partial + 2 init-less; baseline 280,462 rows/97,554 video fingerprints/23 failed/15,294 matches); **`.196` force recovery recovered 21/23** (3 complete origin-retry + 18 forced partial; 2 init-less fragments remained, then moved to Recycle Bin; cleanup videos rescan exit 0, 1,303,777.885 ms, removed=2, analyzed=0, failed=0; final baseline 280,460 rows/97,575 video fingerprints/0 failed/15,294 matches); **2026-12-27 `.197` acceptance recheck: GUI 7/7 tests PASS, PDB pairing 4/4, LocalDumps PASS, actual GUI loaded baseline copy 280,460 rows / 9,169 groups / 20,677 duplicate files / 15,294 stored pairs (evidence `D:\Temp\OpenCodeWork\accept_197`); manual visual checks still pending; **`.198` fixes List -> Large/Extra Large group-grid overlap (`IconGridDelegate`; `view_mode_probe` 326 checks)** (`docs/build-history/0.9.4.193.en.md` §7, `docs/build-history/0.9.4.194.en.md` §4, `docs/build-history/0.9.4.195.en.md` §4, `docs/build-history/0.9.4.196.en.md` §4, `docs/build-history/0.9.4.197.en.md` §4, `docs/build-history/0.9.4.198.en.md` §4); **2026-12-28 acceptance re-confirmation: 30/30 acceptance CTest subset, baseline DB/UI cross-check (280,460 files / 15,294 matches / 9,169 groups / 20,677 files / 0 failed / 18 forced metadata paths), actual `.198` GUI load/preview/Test Mode/Tiles/List/Large/XL overlap 0 PASS (evidence `D:\Temp\OpenCodeWork\accept_198\acceptance_198_summary.txt`); user manual visual sign-off still pending (`docs/build-history/0.9.4.198.en.md` §6)**
2. **(G2 Gate review complete — no promotion)** HEVC/AV1 gates and default `ExactnessPolicy::RefuseAll`/sequential retained; H.264 candidate validation stays opt-in; 5-run cold stats recorded (`docs/build-history/G2-exact-sparse-gate-review.en.md`)
3. Finish final Search/Index/Comparison acceptance re-confirmation — 2026-12-28 evidence collected (`docs/build-history/0.9.4.198.en.md` §6); only user manual visual sign-off remains; S5 full 280k-tree 5-case plan executed 2026-12-28 (`S5-FULL-198`, `.198` §9: 5 measurement cases median AUTO 331,374 / CPU 328,583 / GPU-MAX 324,874 ms; live cancel OK; S6 excludes cancelled run as `cancelled-run`); S5 stays NOT CLOSED — next decide S6 stop-after-N option vs smaller controlled dataset + thresholds

## Blockers

- **Real Windows acceptance** PARTIAL: automated probes, LocalDumps setup, images-only rescan, and full 94,234-video rescan PASS (baseline `D:\Temp\OpenCodeWork\msf_user_index_full_193\app`, exit 0, 27h29m, 280,120 scanned/98,225 analyzed/284 failed); `.194` VFR tail fix recovered 189 of 291 failed videos; `.195` timeline/container fixes recovered **79 of the remaining 102**; `.196` authoritative origin/force recovery recovered **21 of the remaining 23** (18 partial fingerprints via explicit force); the last 2 init-less fragments were moved to Recycle Bin and the cleanup rescan removed them (failed=0, baseline 280,460 rows/97,575 video fingerprints/15,294 matches); `.197` acceptance recheck: GUI 7/7 tests PASS, actual GUI loaded baseline copy 280,460 rows/9,169 groups/20,677 files/15,294 pairs (`D:\Temp\OpenCodeWork\accept_197`); manual visual checks still pending; `.198` view-mode overlap fix (`IconGridDelegate`, `view_mode_probe` 326 checks) PASS; 2026-12-28 `.198` actual GUI load/preview/selection/Test Mode/Tiles/List/Large/XL PASS (`accept_198\acceptance_198_summary.txt`); user manual visual sign-off pending
- **Adaptive decode AUTO**: `.185` per-type buckets implemented/validated on RTX 3080 Ti; actual integrated/slow-GPU hardware validation **DEFERRED (2026-12-21 user, no additional GPU)** — code improvements can continue
- **Sparse production**: default stays `ExactnessPolicy::RefuseAll`/sequential; `.187` G2 4K proof is complete and the `.193` G2 Gate/policy review completed with **no promotion** (HEVC/AV1 gates retained, H.264 candidate validation opt-in only; revisit conditions in `docs/build-history/G2-exact-sparse-gate-review.en.md`)
- **F-1 CONDITIONAL**: NVDEC production adoption **NO**
- GPU MAX share boost: documented gap

## Node / verdict summary

| Area | State |
|---|---|
| A / B / C / D / I | CLOSED / COMPLETE |
| E | CLOSED / NOT ACCEPTED at closure (sparse exactness unproven, RefuseAll retained; .187 G2 proof complete; .193 Gate review complete with no promotion) |
| F-1 | CONDITIONAL (NVDEC production NO) |
| S0–S3 | CLOSED |
| S4 | CLOSED (functional acceptance .112 + product acceptance) |
| S5 | NOT CLOSED (XMP-REAL-001 partial; `.198` real-media sample normal-completion PASS; full 280k-tree 5-case executed/cancelled, S6-excluded; thresholds pending) |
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
