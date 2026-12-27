# Product acceptance runbook / checklist (Search · Index · Comparison)

Purpose: the executable procedure for the 0.9.4 line's **final product acceptance** (Search/Index/Comparison, currently `NOT ACCEPTED`). Results are recorded in `docs/build-history/<version>.*` and `docs/worklog/0.9.4.*`; this document defines the procedure only.

## 0. Prerequisites

- Build: `--version` matches the target build (Finder/Backend both). Real runs use the portable package or the `build-windows-gpu\Release` tree.
- Data: the real dataset root (e.g. `G:\Downloads\ss_twit`). Distinguish runs with an existing index from a first scan, and record which.
- Tools: `%TEMP%\msf_scan.log` (capture from before the run), saved detailed-log JSON (finish popup -> [Detailed Logs] -> Save), screenshots for visual items.
- Rule: **no speculative fixes** — on a crash, collect dump/PDB/logs via `crash-response-runbook` first.

## 1. Index (Load/index) checklist

| # | Check | Expected / evidence |
|---|---|---|
| I-1 | Load completes | The list fills progressively with a responsive window (no freeze). `msf_scan.log` `resultsApply`/`groupFill` numbers |
| I-2 | Scan start/end list | **No churn** - scroll/rows preserved, new groups appended at the bottom only (0.9.4.118+) |
| I-3 | No phantom groups | Deleted files never remain as group members. `diskCleanup missing=N` line present (0.9.4.116+) |
| I-4 | Incremental fingerprint | Only changed/new files counted as `analyzed` (`summary.analyzed` == actual change count) |
| I-5 | Backend survival | No kills/restarts (no 62097), `alive` heartbeats normal |
| I-6 | Summary readability | Rate bases labelled (`throughput (analysis stage)`, `overall/new files/s`, 0.9.4.119+) |

## 2. Search checklist

| # | Check | Expected / evidence |
|---|---|---|
| S-1 | Progress accuracy | analyzed/scanned/unchanged, progress/ETR consistent with reality |
| S-2 | Stop/resume | Stop keeps partial progress (by design); restart honours the frontier |
| S-3 | analysis-failed/unchanged/modified semantics | Detailed logs/detail pane match the stored schema (0.9.4.46+) |
| S-4 | Verification modes (A/B/AB) | Detailed-log `mode` == requested; the AB final pass verifies only one-side-changed pairs (0.9.4.107+) |
| S-5 | Crash/abort resilience | UI recovers on stop/restart/backend loss (one auto-resume, 0.9.4.73+) |
| S-6 | Summary panel | Total/read/index/confirmed pair counts match the telemetry (monotonic) |

## 3. Comparison (results) checklist

| # | Check | Expected / evidence |
|---|---|---|
| C-1 | Group/member/pair counts | `matches` candidates/pairs/groups match the UI and the detailed-log summary |
| C-2 | Badge semantics | `identicalContent` only on **full-content** SHA-256 equality (0.9.4.113+); distinguished from perceptual matches |
| C-3 | Derivatives/copies | Resized/re-encoded copies grouped, no false positives (0.9.4.106 fixtures + real data) |
| C-4 | reduction display | The 100.0% condition matches its documented meaning |
| C-5 | Sort/filter | Sort changes rebuild correctly; the scan-time lock behaves |
| C-6 | File-action integration | After delete/move, `delete/move/prune/forget` logs match the list (0.9.4.105+) |

## 4. Verdicts and recording

- Each item: PASS / FAIL (with reproduction) / N-A (with reason). FAILs become immediate fix-build candidates.
- Summary numbers (wall/analyzed/pairs etc.) are cross-checked 1:1 against the detailed-log JSON and recorded in build-history (see the 0.9.4.118 field cross-check format).
- Final verdicts are per Search/Index/Comparison; promoting `NOT ACCEPTED` -> `ACCEPTED` requires all three PASS and is updated in the same session as the S4/S5 promotion conditions.

## 5. References

- `docs/build-history/0.9.4.118.*` - churn field cross-check example; `0.9.4.119.*` - summary labels.
- `docs/architecture/crash-response-runbook.{ko,en}.md` - crash handling.
- `docs/development-progress.{ko,en}.md` - current queue/verdicts.

## 6. Reusable large-dataset baseline index (2026-12-26)

- Product indexes are persistent per root under `<appDir>\Index\<folderId>\` (`index.sqlite`, `video_cache.sqlite`, `metadata.json`, plus `Index\PerformanceProfile.ini`). The folder id is derived from the canonical root path; `G:\Downloads\ss_twit` is `825f6e53bf5cd543397e7b6c45258edd`. A normal repeat scan reuses the rows and video cache instead of re-indexing everything.
- Keep one full-dataset baseline outside build trees for build-to-build comparisons: `D:\Temp\OpenCodeWork\msf_user_index_full_193\app\Index\825f6e53bf5cd543397e7b6c45258edd` (0.9.4.193 default sequential/`RefuseAll`, all media). Do not scan the kept baseline in place after it is complete; copy its `Index` folder into the candidate app directory before a warm/resume comparison. Unchanged files (size/mtime/quick hash) are skipped and video fingerprints come from `video_cache.sqlite`, so comparisons of build changes do not re-decode the whole library.
- For a cold/full comparison, copy the saved index into a fresh app directory and scan; an engine-version mismatch runs the designed stored-pair revalidation, and a cache-format mismatch triggers the designed one-time cache rebuild. `MSF_VIDEO_SAMPLING=sparse-candidate` shares cache identity with production and must not be mixed into the retained production baseline.
- The original user/build index at `build-windows-gpu\Release\Index\825f6e53bf5cd543397e7b6c45258edd` is left untouched by the copy-based acceptance scans.
- **Baseline completed (2026-12-27 03:58:06 KST):** `.193` `--scan G:\Downloads\ss_twit --media all` exit 0, external **98,963,379.313 ms (27h29m23s)**; `scanned=280120 added=98224 modified=1 unchanged=181611 removed=12 analyzed=98225 failed=284 candidates=1257814 groups=25999 indexedVideos=96950 videoCandidatePairs=1237848`; DB 280,120 rows (182,885 images + 97,235 videos; 96,950 video fingerprints; 285 video `analysis_failed` rows), 15,294 matches, 93,879 video-cache rows, integrity `ok`; hashes in `D:\Temp\OpenCodeWork\msf_user_index_full_193\baseline_manifest.sha256` (`index.sqlite` `1b7dd631...`, `video_cache.sqlite` `7c8b8ba0...`). Full details: `docs/build-history/0.9.4.193.en.md` §7.
- **Baseline refreshed after `.ts`→`.mp4` rename (2026-12-27 07:30:39 KST):** 334 `.ts` renamed to `.mp4` (1 collision `video_ts.mp4`); incremental video-scope rescan exit 0, external **1,838,858.922 ms (30m38.9s)**; 328/334 renamed fingerprinted, 6 failed (corrupt MPEG-TS), 8 extra new videos analyzed OK; baseline now 280,462 rows (182,885 images + 97,577 videos), 97,286 video fingerprints, 291 failed, 15,294 matches, 94,215 cache rows, integrity `ok`; new hashes `index.sqlite` `3513a895...`, `video_cache.sqlite` `422a1b22...` in `baseline_manifest.sha256`.
- **Failed-video recovery with `.194` (2026-12-27 08:37:15 KST):** reset 291 failed video rows to pending once (working copy `D:\Temp\OpenCodeWork\msf_retry_194\app`), rescanned `--media videos` with `.194` GPU exe: exit 0, external 1,286,101.560 ms (21m26.1s), `scanned=97577 added=0 modified=189 unchanged=97286 analyzed=189 failed=102`; **189/291 recovered, 102 remain failed** (100 truncated/timestamp-inconsistent + 2 unreadable/no video stream). Baseline updated: 280,462 rows (182,885 images + 97,577 videos; 97,475 video fingerprints; 102 failed), 15,294 matches, 94,404 cache rows, integrity `ok`; hashes `index.sqlite` `9b130fa5...`, `video_cache.sqlite` `d58b99df...` and retry logs/path lists in `baseline_manifest.sha256`.
- **Failed-video recovery with `.195` (2026-12-27 11:05:05 KST):** reset the remaining 102 failed video rows to pending once (working copy `D:\Temp\OpenCodeWork\msf_retry_195\app`), rescanned `--media videos` with `.195` GPU exe: exit 0, external 1,205,338.914 ms (20m5.3s), `scanned=97577 added=0 modified=79 unchanged=97475 analyzed=79 failed=23`; **79/102 recovered** (71 negative edit-list/pre-roll MP4 + 5 MPEG-TS + 3 WebM; 23 remain: 4 duration-inconsistent + 17 truncated/partial + 2 init-less fragments). Baseline updated: 280,462 rows (182,885 images + 97,577 videos; 97,554 video fingerprints; 23 failed), 15,294 matches, 94,483 cache rows, integrity `ok`; hashes `index.sqlite` `a80437a6...`, `video_cache.sqlite` `16e9392a...`, `metadata.json` `ec8b3278...` and `retry_195_*` logs/path lists in `baseline_manifest.sha256`.
- **Forced recovery with `.196` (2026-12-27 12:03:51 KST):** reset the remaining 23 failed video rows to pending once (working copy `D:\Temp\OpenCodeWork\msf_retry_196\app`), rescanned `--media videos` with `.196` GPU exe under `MSF_VIDEO_FORCE_INCOMPLETE=1`: exit 0, external 981,474.071 ms (16m21.5s), `scanned=97577 added=0 modified=21 unchanged=97554 analyzed=21 failed=2`; **21/23 recovered** (3 complete via decoded-origin retry + 18 forced partial; 2 init-less fragments remain). Baseline updated: 280,462 rows (182,885 images + 97,577 videos; 97,575 video fingerprints; 2 failed), 15,294 matches, 94,504 cache rows, integrity `ok`; hashes `index.sqlite` `f25862c3...`, `video_cache.sqlite` `c04bd843...`, `metadata.json` `3fcd94b8...` and `retry_196_*` logs/path lists in `baseline_manifest.sha256`.
- **Cleanup of the last 2 failed files (2026-12-27 22:00:43 KST):** moved `xOrjEU6bLsh7MmwY.mp4` and `41RyTfzZqUV3_-zD.mp4` to the Recycle Bin (2 files, 2,146,321 B), then rescanned `--media videos` with `.196`: exit 0, external 1,303,777.885 ms (21m43.8s), `scanned=97575 added=0 modified=0 unchanged=97575 removed=2 analyzed=0 failed=0`. Baseline now 280,460 rows (182,885 images + 97,575 videos; 97,575 video fingerprints; **0 failed**), 15,294 matches, 94,504 cache rows, integrity `ok`; hashes `index.sqlite` `28716da3...`, `video_cache.sqlite` `c04bd843...`, `metadata.json` `85fb91a3...` and `cleanup_196_*` logs/removed path list in `baseline_manifest.sha256`.
- **Forced-partial report marker seed (0.9.4.197):** baseline meta `video_forced_partial_paths` seeded with the 18 `.196` force-recovered paths (also copied to `forced_partial_paths_196.txt`); index rewrite changed `index.sqlite` hash to `a979cf6d...` (280,460 rows, 0 failed, 15,294 matches, integrity `ok`). No dataset rescan was required; `baseline_manifest.sha256` updated. The detailed-log report now lists these paths under "Force-recovered (partial fingerprint) files" via `videos.forcedPartialFiles`.
