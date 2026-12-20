# Current State

> The one-page summary a new session reads **first**. Keep it within 80 lines.
> This document is a summary/index; the **originals of verdicts and figures are the linked documents**.

- Updated: 2026-12-20
- Version: **0.9.4.178**
- engine **1.5.2** / cache format **11** (source: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (source: `src/database.h`, `docs/llms.txt`)
- CPU CTest **145/145**, GPU CTest **146/146**
- CI (GitHub Actions) CPU/CUDA **green** — full suite runs, 1 environment-gated test reports `Skipped` (evidence: `docs/build-history/0.9.4.174.en.md` §7)

## Current work

- Process split **P1-P4 complete**, G4/G6 verified (.111)
- **0.9.4.178**: P2 row-coalesced GPU SSIM batches — `video_similarity` gathers candidates across 32-row blocks into shared `ssimBatchPair` batches (max 4096 pairs), remapping results while keeping DP/accounting/CPU-fallback contracts. `video_sim_perf_test` 400-iteration median 329.71→103.27 ms (3.193×), DTW GPU 4.9277→2.0456 ms (2.409×), 40×140 boundary test PASS. Pinned staging deferred for no large-batch gain. Defaults/engine/DB/schema/cache unchanged
- **0.9.4.177**: P0 sweep stage split (`hwDownloadMs`/`swsMs`, additive `videos.*` telemetry) + deferred hardware-sample download (only target-matched frames; field f44: decoded 26,860 vs sampled 113) + D3D11 VideoProcessor GPU-scale trial recorded as NOT ACCEPTED (pixel/hash parity mismatch, removed). D3D12VA remains opt-in, default D3D11VA
- **0.9.4.176**: GPU pipeline increment — fused one-DCT normal+mirror pHash (`hashBatchPair`), fused normal+horizontal-flip MSSIM (`ssimBatchPair`), per-sweep sws context reuse, opt-in D3D12VA decode (`MSF_VIDEO_HW=d3d12va`, default d3d11va unchanged). CUDA pair parity pinned; 0.9.4.175 permanently archived in `backup/archive/v0.9.4.175/` (0.9.4.176 also archived in `backup/archive/v0.9.4.176/`)
- **0.9.4.175**: TemporalAnchorV3 review fixes — symmetric both directions, union of start-confirmed and ending-first branches, ending-pool/offset-check/short 3-zone alignment. Reference replay 19/20 DUP, cross FP 0. Still experimental opt-in/report-only, LegacyV3 default unchanged, V1/V2 frozen
- V1 (.172) / V2 (.173) / V3 (.174→.175) implemented in order. None adopted as default
- **CI reproducibility**: pinned vcpkg baseline, dav1d patch, binary caches; the four environment-dependent tests are no longer excluded and decide for themselves (SKIP exit 77)
- **CI reproducibility**: pinned vcpkg baseline, dav1d patch, binary caches; the four environment-dependent tests are no longer excluded and decide for themselves (SKIP exit 77)

## Continuation (next 3)

1. Run and record the real-Windows acceptance items (LocalDumps+PDB, full user-dataset rescan, Test Mode toggle/scratch isolation, preview/selection, Tiles/ListMode, large-dataset traversal) — procedure: `docs/architecture/product-acceptance-runbook.en.md`
2. Re-confirm the final Search/Index/Comparison acceptance
3. Close the GPU MAX share boost gap (documentation basis)

## Blockers

- **Real Windows acceptance** not finished
- **Sparse production** blocked by `ExactnessPolicy::RefuseAll`
- **F-1 CONDITIONAL**: NVDEC production adoption **NO**
- GPU MAX share boost: documented gap

## Node / verdict summary

| Area | State |
|---|---|
| A / B / C / D / I | CLOSED / COMPLETE |
| E | CLOSED / NOT ACCEPTED (sparse exactness unproven, RefuseAll) |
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
