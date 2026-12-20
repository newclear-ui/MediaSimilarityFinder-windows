# Build Status

- Current development version: **0.9.4.184** - adaptive D3D11VA/SW video decode (AUTO + profile INI). Added additive `PerformanceProfile.ini` `[videoDecode]` probe result and `VideoFingerprintEngine` adaptive selection: with `MSF_VIDEO_HW` unset, D3D11VA and forced-SW open+decode+close are timed on up to 8 s of the first uncached video, 96×96/32×32 frames/timestamps must match, HW is selected only when ≥5% faster, and the result is cached in the profile; `gpuEnabled=false` forces SW, explicit env overrides are retained. Historical 219 cold 343.644→342.099 s (−0.45%, single-run variation; 132 matches / TP 132 / FP 0 / all fields and scores identical; probe HW 3.06× faster); 1,000-sample cold 931.702→917.062 s (−1.57%, single-run variation; 999 fingerprints / 135 candidates / 0 groups / same `f0332.mp4` failure; probe HW 1.60× faster). Engine/DB/schema/cache/verdicts unchanged; root backup only (no permanent archive addition)
- Official preserved baseline: 0.9.2.32 — Large-result Match streaming and report retention bounds
- Windows CPU: 0.9.2.35–0.9.2.39 — VS18 2026 build, UI rewrite rounds
- CUDA validation: 0.9.2.40 — RTX 3080 Ti, Toolkit 13.4, 38/38 PASS
- Historical (0.9.4.74): **merged audit and telemetry-exit fix.** A deterministic walker-exception test reproduced the user's `0xC0000409`; its symbolized test stack showed `TelemetryRecorder::~TelemetryRecorder` destroying a joinable sampler thread after scan unwind. RAII stop/join plus `ScanWorker::abortTelemetry()` in both catch handlers fixes that abort path. Also: walker/consumer exception-safe join, count-phase progress/logging, producer-side `readProgress` separated from consumer `walked`, stale listing reset, restart scheduled before failure UI, and one-shot replay of saved `BackendScanConfig` after READY. The user's original .72 dump has no matching PDB, so exact caller identity remains unproven; .74 emits PDBs. Engine 1.5.0 / DB 1.0.4 / benchmark schema 9 / cache format 9 unchanged. Existing quickHash I/O policy and stdout backpressure risk were not changed. See `docs/build-history/0.9.4.74.*`
- Historical (0.9.4.75): **Test Mode reintroduction plus scroll/thumbnail follow-up.** Toolbar `Test` toggle (`ui/testMode`) runs the unchanged backend scan path in a unique per-run `<appDir>/TestMode/...`; existing index, video cache, profile, and thumbnail DB bytes remain untouched. Scroll gate covers sliderMoved/actionTriggered and scrollbar-focused wheel/keys; thumbnails use in-flight dedup plus one coalesced zero-delay burst layout deferred during scroll gestures; grid anchors use viewport-center measurement with exact content-offset restoration. Scheduler/worker/decode policy untouched. Engine 1.5.0 / DB 1.0.4 / benchmark schema 9 / cache format 9 unchanged. See `docs/build-history/0.9.4.75.*`
- Historical (0.9.4.29): **D3 duplicate `decode` / `decodePreserveAspect` cost measurement (measurement-only, PASS). The verify-miss path decodes the same file twice, 12,962 calls each per scan, and the second call costs 0.8568 ms/call = 49.60 % of `verifyDecodeMs`, 39.19 % of `verifyMs`, 38.47 % of `analyzeMs`; the split identity holds exactly (`decodeSplitOverMs = 0.000000`). The second decode is NOT redundant work: `f` is fixed 32x32 and `a` is aspect-preserving and the scoring plan consumes both, so removal would be an accuracy regression. D2 conclusions unchanged**
- Historical: **0.9.4.30 — Automatic CPU-usage 10–90% normalization. The user-visible CPU control, stored `ResourcePolicy.cpuPercent`, and engine input always match; presets, GPU policy, scheduler, worker, and GPU-batch formulas are unchanged**
- Historical: **0.9.4.35 - EXIF Orientation query path correction (production defect fix). The product queried /app1/ifd/exif/{ushort=274}, which WIC rejects with WINCODEC_ERR_BADPROPERTYKEY, so rotation was never applied anywhere. Fixed with one shared helper used by all three call sites (fixed fingerprint, aspect fingerprint, display color): tries /app1/ifd/{ushort=274} for JPEG then /ifd/{ushort=274} for TIFF and returns on the first VT_UI2 value. No container branch, no XMP fallback, no new framework. Gate A PASS: fixtures 1-8 read, values match, baseline applied 7/7 (orientation 1 is the identity), 90/270 fixtures really change source size 209x248 to 248x209. Gate B PASS: f/a byte parity 8/8. Gate C PASS: exhaustive 5,579,470 pairs unchanged (457,126 groups, 0 verdict diffs). Dataset EXIF re-measured: 8 files carry metadata, all orientation 1, so the corpus holds no rotated image; those 7 TIFF files prove the /ifd/ path works. Cost of the fix measured at 0.02870 ms per file, and a JPEG does not pay it because the helper returns early. EXIF regression added to --selfcheck and registered in CTest: 11 to 16 checks, CPU 80/80 to 81/81, GPU 81/81 to 82/82. **Gate D PASS: I-2 = READY FOR PRODUCTION IMPLEMENTATION, but production integration is NOT performed and adoption remains NO.**
- Active node: **process split P1–P4 complete; 0.9.4.184 adds adaptive D3D11VA/SW video decode (AUTO + profile INI), 0.9.4.81 added selectable matching-verification modes (Settings option Stable/Fast/Auto; A/AB changed-file filter) plus B 1000-file slice windowing with per-window checkpoints and an image-phase resume frontier; verdict unchanged.** Next is real-Windows acceptance (LocalDumps+PDB capture, full user-dataset rescan, Test Mode toggle/scratch isolation, preview/selection, Tiles/ListMode, large-dataset traversal), then final Search/Index/Comparison acceptance and integrated/low-end GPU adaptive-decode validation. GPU MAX share boost remains a documented gap. Sparse production remains blocked by `ExactnessPolicy::RefuseAll` by default; 0.9.4.183 opt-in validation PASS (default adoption deferred pending 4K H.264/HEVC/AV1 proof). F-1 CONDITIONAL with NVDEC production adoption NO. Historical Node I/D line: D9a PASS; D9b NOT ACCEPTED; D9c PASS; D9d PASS; D1 PASS (root cause); D2 PASS (Path C DEFERRED); D3 PASS; I-1 shared GrayImage candidate DEFERRED; I-2 shared WIC source candidate passed all gates after the EXIF correction (production adopted in 0.9.4.36)
- Performance experiment records: every tuning / profiling / benchmark / bottleneck investigation is preserved **regardless of outcome**, including refuted hypotheses, measurements, run conditions, refutation reasons and future revisit conditions. Detailed numbers go in the version Build History; `docs/worklog/0.9.4.*.md` carries the **Performance / Tuning Experiment Index** linking the lineage (D9a BASELINE → D9b NOT ACCEPTED → D9c PASS → D9d PASS → D1 PASS → D2 PASS with Path C DEFERRED → D3 PASS) with every surviving, deferred and refuted candidate. `NOT ACCEPTED` / `REJECTED` / `DEFERRED` / `LOW PRIORITY` are current-condition verdicts, not permanent retirements, and are never deleted. Refuted by measurement so far: cache capacity 32, scoring-path duplication, `WICBitmapInterpolationModeFant`, EXIF skip, cache mutex contention, the Factory2 fallback, and raw OS file-open handling. Deferred with explicit revisit conditions: candidate A, and candidate C (`CreateDecoderFromStream` + `HandleStream`). Open follow-up from D3: produce `f` and `a` from a single decode. See `src_unpacked/AGENTS.md` item 9 and `docs/document-naming.*.md` section 2-1.
- D3 scope note: **measurement-only, no optimization, no production behavior change.** `verifyBuffersFor` now hands `decode()` and `decodePreserveAspect()` one telemetry accumulator each and folds them back into the combined D9d `decode` member via `mergeDecodeTelemetry`, so every D9d key keeps its exact previous meaning. `schemaVersion` stays 9. Engine 1.5.0 / DB 1.0.3 / cache v9 unchanged. SSIM, threshold, candidate, grouping, verdict, CPU-fallback and CUDA semantics all unchanged. Groups 156,211 across 5 measured runs (the D9a 156,152 differs only because D2 added TIFF 14 + ICO 12 to the dataset)
- D3 two defects recorded permanently: the pre-register's claim that `calls`/`aspectCalls` were also merged was wrong (only the timers were), and a missing member-by-member telemetry transfer in `ScanPipeline::analyze` made the first run read a silent 0 until the two new fields were transferred. See `docs/build-history/0.9.4.29.*.md` sections 5.1.1 and 11
- Last completed Windows build/test line: **0.9.4.184**
- Last completed v0.9.4.184 build: Core + GUI + Backend Release build PASS on both CPU and GPU trees
- Last completed v0.9.4.184 test run: **CTest 145/145 PASS (CPU, 275.959 s)**, **146/146 PASS (GPU, 283.776 s)**
- Last completed v0.9.4.174 CI run: **GitHub Actions CPU `44970419937` / CUDA `44970431675` success** at `b94e627` — full suite (145 each), 144 Passed + `reveal_window_test` Skipped (hosted runner cannot report shell selections; the product-independent control reveal fails the same way). Cache-hit wall clock 22 min / 18.4 min. See `docs/build-history/0.9.4.174.*` §7
Last completed v0.9.4.184 validation: historical 219 samples cold 343,644.038→342,099.233 ms (−0.45%, single-run variation; all 219 rows / 132 matches / TP 132 / FP 0 / scores identical, probe HW 421.821 vs SW 1,289.820 ms = 3.06×); 1,000 mp4 sample cold 931,701.875→917,062.338 ms (−1.57%, single-run variation; 1000 DB rows / 999 fingerprints / 135 candidates / 0 groups / same `f0332.mp4` failure identical, probe HW 274.228 vs SW 439.482 ms = 1.60×); policy harness gpuEnabled=false → HW 0/no probe, profile SW → HW 0/reused, profile HW → HW 2/2/reused; 4 binaries --version 0.9.4.184; check_docs OK; backups verified: src 1,080 files (missing/extra/mismatch 0), portable 103 entries + `--smoke` PASS, root rotation recycled `.179` src/portable to Recycle Bin, permanent archive remains 174/181/182
- Current (0.9.4.184): **adaptive D3D11VA/SW video decode (AUTO + profile INI).** Additive `[videoDecode]` profile section, bounded first-uncached-video HW/SW probe (parity + ≥5% threshold), profile reuse, CPU_ONLY/GPU OFF SW forcing, explicit env override retention. Engine/DB/schema/cache/verdicts unchanged. See `docs/build-history/0.9.4.184.*`
- Previous (0.9.4.183): **exact sparse/sample-only candidate opt-in validation.** Repaired sparse executor contracts and added explicit `MSF_VIDEO_SAMPLING=sparse-candidate` validation mode; 1,000 2.272× shorter, historical 3.985× shorter with full parity; default remains `ExactnessPolicy::RefuseAll`/sequential pending 4K H.264/HEVC/AV1 proof. `.182` archived (174/181/182); engine/DB/schema/cache/verdicts unchanged. See `docs/build-history/0.9.4.183.*`
- Previous (0.9.4.181): **8-worker parallel dataset fingerprint hashing + historical-sample/NVDEC cross-validation.** Cache-miss whole-file SHA-256 work is parallelized across up to `min(8, hardware_concurrency)` workers while sorted manifest, cache callbacks, progress, and cancel/failure states stay on the calling-thread contract; diagnostic `MSF_DATASET_FP_THREADS=1..64`. Defaults D3D11VA/LegacyV3 and engine/DB/schema/cache verdicts unchanged. See `docs/build-history/0.9.4.181.*`
- Previous (0.9.4.180): **P2 rolling async video dispatch + scan stage profiling.** Rolling worker window replaces fixed-wave joins; additive `VideoBuildStats`/JSON `videos` stage fields and headless `stages ...` line; diagnostic `MSF_VIDEO_THREADS`; default D3D11VA/LegacyV3 and engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.180.*`
- Previous (0.9.4.179): **P3 NVDEC/Vulkan Video opt-in.** FFmpeg vcpkg features `nvcodec`+`vulkan`; `MSF_VIDEO_HW=nvdec` (AV_HWDEVICE_TYPE_CUDA/AV_PIX_FMT_CUDA) and `=vulkan` (AV_HWDEVICE_TYPE_VULKAN/AV_PIX_FMT_VULKAN) alongside D3D11VA default/D3D12VA opt-in; deferred download/fallback reused. Field-50 search+compare time SW 447.322 s → NVDEC 170.564 s (2.623×), D3D11VA 181.517 s, D3D12VA 176.874 s, Vulkan 199.272 s; QSV/AMF hardware absent. Engine/DB/schema/cache/defaults/verdicts unchanged. See `docs/build-history/0.9.4.179.*`
- Previous (0.9.4.178): **P2 row-coalesced GPU SSIM batches.** `video_similarity` precomputes hamming/candidates per 32-row block and packs eligible rows into shared `ssimBatchPair` batches (max 4096 pairs), mapping scores back with identical DP math and row-equivalent fallback/telemetry. Engine/DB/schema/cache/defaults/verdicts unchanged. See `docs/build-history/0.9.4.178.*`
- Previous (0.9.4.177): **P0 decode-stage split + deferred HW sample download.** `VideoDecoder::framesAt` only calls `av_hwframe_transfer_data` when a decoded frame matches a sample target (reused across targets of the same frame), eliminating intermediate-frame downloads. Stage split `sweepHwDownloadMs/sweepSwsMs` → `VideoBuildStats` → additive `videos.hwDownloadMs/swsMs(+State)` JSON. D3D11 VideoProcessor 96×96 GPU scale trial removed (parity mismatch). Defaults/verdicts/versions unchanged. See `docs/build-history/0.9.4.177.*`
- Previous (0.9.4.176): **GPU pipeline increment (additive acceleration).** `hashBatchPair` one DCT normal+mirror (odd-horizontal sign flip, shared median) removes second H2D/launch/sync; `ssimBatchPair` fused normal+horizontal-flip 36-window MSSIM max removes duplicated packing/upload; decoder sweep reuses `SwsCache` per sweep; opt-in `MSF_VIDEO_HW=d3d12va` keeps default d3d11va; tests extended. Engine/DB/schema/cache/defaults/verdicts unchanged; field scan throughput and device-resident preprocessing remain follow-ups. See `docs/build-history/0.9.4.176.*`
- Previous (0.9.4.175): **TemporalAnchorV3 review fixes (experimental opt-in).** Symmetric both directions; long-form OR-union of start-confirmed (center run3 ladder + last-300 s ending reps 2-of-3) and ending-first (last-6 pool 3-of-4, anchor=pool first, backward -60/-180/-600 run3 ladder + center ladder 2-of-3); real-frame-time refinement and offset-difference check; band early gate and short 3-zone path; tests expanded. V1/V2 frozen; no Gate PASS, no default promotion. See `docs/build-history/0.9.4.175.*`
- Previous (0.9.4.174): **TemporalAnchorV3 user-specified algorithm, product implementation (experimental opt-in).** Band gate (shorts abs≤90 s / long ratio≤1.2) + tolerant 3-of-4 ordered run + ending-first ladders + offset refinement (±10 support argmax) + fixed center/ending reps 2-of-3; V2 unified verdict mapping reused; ScanPipeline strat==3 report-only wiring + GUI V3 entry + IPC/backend mapping. Measurement basis: longform ad-capture experiment (start saturates at 300 s, tolerant run 10→15/20, center rep3 56/60, end rep3 57/60, cross FP 0). V1/V2 frozen; no Gate PASS, no default promotion. See `docs/build-history/0.9.4.174.*`
- Current (0.9.4.173): **TemporalAnchorV2 bidirectional reading path (experimental opt-in).** Reverse ending search (edge-elevated credits detection, never blackness-alone) + length policy + per-segment offsets (≤2) + unified score/verdict mapping; union single-sweep anchor index (no duplicate full decode, memory-only, V3 byte-identical); report-only ScanPipeline wiring (armed scans keep identical match sets) + GUI V2 entry. Lead validation: L same DUP 12/15 both (V2 scores 90/100 vs 85/95), f same verdict DUP V1 1→V2 5, cross FP 0 both sets; GoT same-episode visually verified true catches; mini mid-roll corrected; no Gate PASS, no default promotion. See `docs/build-history/0.9.4.173.*`
- Current (0.9.4.172): **TemporalAnchorV1 independent reading path (experimental opt-in).** Opening/anchor/offset/ending verification (src/temporal_anchor.*); GUI video-tab strategy selector + IPC/backend/snapshot; VideoBuildStats.anchor* telemetry (report-only); V3 default byte-identical, no engine/format/cache changes. Lead validation: L reenc/flip DUP 85-95, L01/L04 leads DUP (off=45/30), L03/L05 UNCERTAIN, L02 DIFF (dark HDR); f leads 0 DUP (44 UNCERTAIN), 0 cross FPs; no Gate PASS, no default promotion. See `docs/build-history/0.9.4.172.*`
- Current (0.9.4.171): **V cohort sampling (G1-G8 probe plans + structure-windowed kept).** make_cohort_plan (opening/longStruct, main-start candidates, reverse-from-T endpoints ascending, last-60 s longPrecise, single sequential sweep); selectKeptStructured (per-window best + kMinVariance floor + soft target, confidence >= 0.30 else fallback); longStruct/longPrecise consumed on the structured path only; uncertainBoost/boostFrames/partialClip stay logged no-ops; cohortId/cohortStructured/structWindows telemetry (report-only). Default fingerprints byte-identical; accuracy gates unmeasured - long-form evaluation awaits user 30 min / 1 h / 1 h+ paths. See `docs/build-history/0.9.4.171.*`
- Current (0.9.4.170): **D3D11VA hardware decode (partial F-2 revisit).** Try-HW-fallback-SW in VideoDecoder (open/sweep/color/sparse); hwUsed/hwBackend/hwCodec/hwFallbacks through VideoBuildStats into additive videos.hwFiles/videos.hwFallbacks; engine counters + backend status + GUI hwLbl_ bottom-bar indicator; QSettings ui/hwDecode + hwAvailable/hwBackend/hwUsed/hwCodec recording; MSF_VIDEO_HW=off forces software. Field: 50/50 HW, 1.26x speedup, 1-file 2-bit drift, 0 verdict flips on 1225 cross pairs. See `docs/build-history/0.9.4.170.*`
- Current (0.9.4.169): **V4 post-SSIM coverage (rawCov split, coverageGate split, dump probe).** Coverage uses the same evidence as the score; negatives fall to ~0 while positives keep ~1; scores bit-identical. clip05 conclusively diagnosed (sampling-moment mismatch via SSIM rejection). V4 strict gate stays diagnostic OFF. See `docs/build-history/0.9.4.169.*`
- Current (0.9.4.168): **V3 segmented kept selection becomes the production default (legacy rollback via MSF_VIDEO_KEPT=legacy); the selection method joins the cache identity (+seg/+var, one rebuild, no engine/format bump). V2 probe retained diagnostic as runner-up with reuse entry point recorded. See `docs/build-history/0.9.4.168.*`
- Current (0.9.4.167): **Start-time basis fix + V2/V3/V4 diagnostic build.** Stream-time offset normalized (offset files now fingerprint identically); V2 probe, V3 segmented select, V4 coverage gated behind diagnostic env vars with unvalidated thresholds. Engine/cache bumped once for the verdict change. See `docs/build-history/0.9.4.167.*`
- Current (0.9.4.166): **Timestamp-trust investigation + NOPTS counting (P1).** Same testsrc at stream start 0 vs +2.5 s: the whole kept grid shifts by exactly 2.5 (kept 2 vs 3) -- same content can miss as a duplicate. NOPTS substitutions counted end-to-end (0 on clean files). No judgement/storage/protocol/version changes. See `docs/build-history/0.9.4.166.*`
- Current (0.9.4.165): **Cancelled video builds never settle (P1 regression fix).** Harvest checks `control->cancel`: aborted builds keep the admission skeleton (pending, retried next scan), are not counted as failed, and trace as `"cancelled"`. Genuine failures unchanged. Deterministic scenario D pins it (FAIL-first verified). See `docs/build-history/0.9.4.165.*`
- Current (0.9.4.164): **MSSIM timing attribution + decode error accounting (P2).** `gpuMs` wraps only the real `ssimBatch` call; sub-threshold vs failed batches attributed separately; decode anomalies (rejected packets, non-EOF reads) counted from `framesAt` through `VideoBuildStats` to additive `videos.decodeErrors`. Telemetry-only, verdict-neutral. See `docs/build-history/0.9.4.164.*`
- Current (0.9.4.163): **GPU batch/CPU crossover measurement (P2).** `ssimBatch` vs CPU per-pair sweep (crossover 32-64) + pHash chunk sweep, pinned with exactness assertions. Gate 8 and chunk 256 kept: real per-row gated pairs never reach the winning range and the change would force an engine-bump re-verify. No product-code change. See `docs/build-history/0.9.4.163.*`
- Current (0.9.4.162): **Match-path MSSIM time split aggregation (P1).** `VideoSimilarityStats.cpuMs` times CPU-fallback frame_ssim; `videoMatchGpuMs/CpuMs/Submitted/Completed` flow AnalyzeTelemetry merge → ScanStats → additive `analyze`-section JSON keys, harvested sequentially from temporal workers. Telemetry-only, verdict-neutral. See `docs/build-history/0.9.4.162.*`
- Current (0.9.4.161): **Decode-stage cost split measurement (P1).** `decodeMs` (sweep wall) + `phashCpuMs` (CPU hash only) flow VideoBuildStats → `addVideoStages` → additive `videos.*` JSON keys with measured/not_measured states. Telemetry-only, verdict-neutral. See `docs/build-history/0.9.4.161.*`
- Current (0.9.4.160): **quickIdentity cache-identity reliability pins (P2).** Same-path isolated DBs pin front/mtime misses and the documented tail-only residual hit (full-content hashing stays rejected on I/O cost). New `video_cache_identity_test`. No judgement/storage/protocol/version changes. See `docs/build-history/0.9.4.160.*`
- Current (0.9.4.159): **Comparison-engine row-buffer reuse (P2).** Thread-local DTW-row workspace removes per-row heap churn with untouched math/order (bit-identical scores); pHash staging reserved once; new `video_sim_perf_test` pins determinism and records CPU/GPU A/B (speedup NOT ACCEPTED inside noise, structural PASS). No judgement/storage/protocol/version changes. See `docs/build-history/0.9.4.159.*`
- Current (0.9.4.158): **Partial-fingerprint cache ban + sample completeness contract.** `framesAt` clears and fails on cancel/emit-error, drains EOF, excuses only trailing targets within endpoint-quantization slack of the last decoded frame; `build()` re-checks cancel before `memoryStore`/`savePersistent`; `kCacheFormatVersion` 9->10 purges possibly-incomplete rows; `gpuSubmitted`/`gpuCompleted` split off legacy `gpuPairs`. New `video_complete_test` pins all of it. No judgement/storage/protocol changes. See `docs/build-history/0.9.4.158.*`
- Current (0.9.4.157): **Video thumbnail fix + AV1 software decode.** `compress()` selects `TJSAMP_GRAY` for single-channel input (previously hardcoded `TJSAMP_420` failed every analyzed-video thumb); new `video_thumb_e2e_test` pins the engine-art fetch path; vcpkg ffmpeg gained `dav1d` for AV1 SW decode. No judgement/storage/version changes. See `docs/build-history/0.9.4.157.*`
- Current (0.9.4.156): **V video tab round 1.** Settings dialog Video tab (mode + short/mid/long groups + uncertain-boost + partial-clip, 15 QSettings keys with clamping and INI round-trip); BackendScanConfig.videoPolicy rides IPC into a per-scan engine snapshot; short-form interval drives the uniform sweep (long-form waits for local windows); kept soft targets trim variance-ranked frames chronologically; policy column + generation suffix prevent cross-policy cache mixing; pending items log explicit no-ops. Telemetry shape and verdict functions unchanged; no engine/DB/schema/cache bumps. See `docs/build-history/0.9.4.156.*`
- Current (0.9.4.155): **Honest decodedFrames.** `framesAt`/`framesAt96Plus32` report actually-decoded frames (incl. discarded intermediates) via optional `decodedOut`; `build()` uses the sweep count (sparse: `SparseSeekStats.decoded`); `video_real_test` pins decoded>=kept/sampled. Telemetry shape unchanged, engine/DB/schema/cache/protocol/version bumps none. See `docs/build-history/0.9.4.155.*`
- Current (0.9.4.154): **Kill-durability D1 crash marker.** `meta.scan_dirty` is planted in its own autocommit right after the index opens and deleted by a function-scope RAII guard on every settled exit; only a forced kill leaves it set, forcing one B-equivalent full verification on the next A/AB regardless of `match_baseline`. No engine/DB/schema/cache/protocol/version bumps. See `docs/build-history/0.9.4.154.*`
- Current (0.9.4.153): **Directed re-review P1-A/P1-B exit-path fixes.** Partial adoption on a valid baseline now deletes `match_baseline` inside the adopt transaction (was: preserved), forcing one full verification next scan. Cancel/exception/engine-reported failure with applied changes invalidates the baseline; the engine-failed report emits `failed|msfChanged=N` instead of "Scan complete". No engine/DB/schema/cache/protocol/version bumps. See `docs/build-history/0.9.4.153.*`
- Current (0.9.4.148): **Re-verify button added to the toolbar layout.** 0.9.4.134 had created the button but never called `toolBar_->addWidget`, so it floated unlaid-out at (0,0) underneath the folder field. One added line places it between Load and Scan; the ui_settings_test order pin fails before the fix and passes after it. Display only; verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.148.*`
- Previous (0.9.4.147): **None sort remembers the loaded/scan order.** `noneOrder_` is refreshed only while the sort mode is None; Name/Similarity/Group-size fills no longer overwrite it. Returning to None restores the original list order (new roots appended), and the scan start/end reorders still record the scan's None order. Display only; verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.147.*`
- Previous (0.9.4.137): **Preview gauge: 0.05-step snapping + two-decimal ratio bubble.** The zoom slider snaps to 0.05 x 128 (6.4 px) stops (0.40..2.00, 33 stops) so a 0.9 -> 1.0 move is 0.90 -> 0.95 -> 1.00; `previewSizeChanged` carries the snapped size only (raw valueChanged unused by the GUI); the drag bubble shows two decimals (0.50/0.95/1.00); singleStep 6 px / pageStep 26 px. Display-only; verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.137.*`
- Previous (0.9.4.136): **Preview-size gauge: 1.0 reference + drag ratio + list-view disabled.** The right-pane zoom slider is a ZoomSlider subclass: a light gray vertical line + tick at the 1.0 reference (default 128 px; dimmed when disabled), a ratio bubble (one decimal: 0.5/1.1/1.5) above the handle while dragging, and `setViewMode` disables the control (Qt gray style) in list view. New tooltip key `zoomTip`, objectName `zoomSlider`. Display-only; verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.136.*`
- Previous (0.9.4.135): **Test Mode difference report + Yes/No index adoption.** A completed Test Mode scan compares its scratch index with the main index (changed/added/removed -- scope-limited, ignore list excluded -- and the pair-set symmetric difference) and the GUI shows a non-modal Yes/No dialog. Yes sends APPLY_TEST_RESULT; the backend adopts the scratch state into the main index in ONE transaction (ATTACH + DELETE/INSERT SELECT over files/matches/thumbs/content_hash/file_trace/meta) -- atomic, rollback on failure/cancel, no file swap or WAL issues. No leaves the main index untouched (the 0.9.4.127 isolation contract holds). After adoption the thumbnail store/forget base return to the main index and thumbnails are pruned. Verdicts/storage/protocol (kProtocol 1)/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.135.*`
- Previous (0.9.4.134): **Fast-rescan setting + forced duplicate re-verification.** Settings > General gains "Fast rescan (compare size/mtime only)" (default OFF = strict): stored rows whose (size,mtime) match and that will not be re-analyzed skip the 64 KiB hash read in the walk (ScanCallbacks.skipQuickHash; files to analyze, stat mismatches and video regrids still hash; detailed log records config.fastRescan). Toolbar "Re-verify" re-reads stats + 64 KiB hashes of stored duplicate members only, re-analyzes the changed ones (images batched / videos single) and re-verifies/rediscovers only pairs touching a change via the targeted pass (d=8); rows, pairs and the match set update in ONE transaction (new Database::saveMatchesNoTransaction; cancel/failure rolls back). REVERIFY_INDEX IPC (additive) + Load-style UI + counter status line. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.134.*`
- Previous (0.9.4.133): **System CPU metric corrected.** `TelemetryRecorder::sampleOnce` computed `1 - idle/(idle+kernel+user)` while GetSystemTimes kernel time already includes idle, so an idle machine always read `1/(2-u)` (>=50%) and every value was inflated (field: 66.7% for a true ~50%). Fixed with header-inline `msf::systemBusyPercent(dI,dK,dU) = (dK+dU-dI)/(dK+dU)` (empty=0, clamp) plus five unit checks in benchmark_test. Historical cpuSysMean values in logs/dialogs from 0.9.4.88-132 are inflated (66.7% -> true ~50%; original records kept, correction reason recorded). Walk-only attribution (exact product Scanner path, 177,887 files): app 1.66% of the machine (metric accurate), Windows Defender ~31%, system total 65.2% -- the real CPU consumer is antivirus; excluding the scan root in Defender is recommended. JSON keys unchanged (value definition corrected). See `docs/build-history/0.9.4.133.*`

- Previous (0.9.4.132): **Load populates the search summary.** `onResults(wasLoad)` now fills the left summary from the loaded set (total/read/indexed = loaded files, similar groups = groups_.size(), duplicate files = list-based, pair verify = "- / N" stored pairs, search time = load duration), the status bar uses the new `loadDone` key instead of the scan wording, progress goes to 100%, and `loadedSummary_` clears on the next scan answer / scanFinished. Summary value labels gained objectNames for automation. Display-only; verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.132.*`
- Previous (0.9.4.131): **Counters unified to the displayed result set.** The summary panel's "Similar groups" row now uses `groups_.size()` (clusters in the visible list; the old finished-message pair count read 0 on rescans that recompute nothing). The GUI worker computes deduplicated pair counts (128-bit path-pair key) and per-kind group/duplicate-file counts (path union-find) from allMatches_ (quick-load + this scan's emissions) and overrides the telemetry record via `applyDisplayedResultStats`, so JSON pairs/groups/image*/video* describe the displayed set. candidates/reductionPct stay scan-scoped; the CLI journal keeps the scan-scoped basis (0.9.4.126 contract). Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.131.*`
- Previous (0.9.4.130): **Match-set completeness baseline (A/AB self-heal).** New DB meta key `match_baseline` records the engine version under which a full-coverage verification last completed for an index. When it is missing for the current engine (fresh index, or one written by 0.9.4.81-0.9.4.129 whose live pass never persisted pairs), A/AB run this one scan as a B-equivalent full pass (changedPtr=nullptr, live off) and stamp it on completion; cancelled/failed scans do not stamp and retry. Engine-version bumps invalidate the baseline automatically. Zero re-fingerprinting. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.130.*`
- Previous (0.9.4.129): **Hybrid (AB) live-match loss fixed (live-index off-by-one).** `ScanPipeline::addAndMatch` emitted matches before the new file entered `files_`, so `liveEmit`'s bounds check rejected every live match since 0.9.4.81; AB's final pass skips both-changed pairs as live-owned, so fresh/rescan AB results were always 0 groups (field: groups 0 / duplicate files 0). Fix: emit after registration, fold AB live pairs into report/telemetry via a path-keyed union-find (no double counting in A/B), feed the live pipe only in A/AB (Sequential keeps post-walk verification and exact pending sets), and show the system CPU mean (cpuSysMean) in the search-summary CPU row. Thumbnail absence was a consequence of 0 groups. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.129.*`
- Previous (0.9.4.128): **Shared image-decode source (3 file opens -> 1 per image).** `decodeWicBranches` branch C (BGRA) + new `decodeTriple()` feed `imageBatch` from one shared decoder; per-branch validity preserved; raw color path deleted. Same-file A/B cold 5.12 s -> 3.02 s with identical verdicts (scanned=4 analyzed=4 failed=0). Release/debug-lib link corrected (CONFIG-first + release HINTS; FAIL-first link failure on missing debug tree). Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.128.*`
- Previous (0.9.4.127): **Test Mode XMP regression test (real-pipeline verdicts).** New `test_mode_xmp_test` drives one production scan + one Test Mode scan over 5 synthetic XMP JPEGs and asserts pair verdicts (a1-a2, b1-c1 same rotation, no cross pairs, d1-a), Test Mode parity, and production index byte invariance (14 checks). Two test-only bugs fixed along the way (APP1 splice position, b1-c1 assertion). Verdicts/storage/protocol/engine/DB/schema/cache unchanged; CTest registrations 125->126. See `docs/build-history/0.9.4.127.*`
- Previous (0.9.4.126): **Benchmark journal recovery CLI (`--benchmark-recover`).** New entry `--benchmark-recover <log-dir> --suite <id> [--run <id>]`: refuses while a live run holds the suite lock, replays runs.jsonl lock-free into summary.json, never writes the journal. Accepted on the real XMP-REAL-001 journal (7 cases, 21 SUCCESS) with exit 0 and an unchanged 29-line journal. 17 parser checks + 6 recovery behaviour checks. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.126.*`
- Previous (0.9.4.125): **QuickLook pipe loss-proofing + color_thumb keep-as-is ruling.** The action's pipe send was a synchronous `WriteFile` that would block the GUI thread forever on a wedged server. Fix: overlapped I/O + 5 s wait, `CancelIo` on timeout then fail (open stays synchronous). Regression test gains a wedged case (connected, unread, 64 B buffer + 4 MB payload): old code hung 60 s (killed) -> fixed fails in 5.0 s. color_thumb: no code change, keep-as-is recommended (awaiting confirmation) - the test guards the exact production decode functions and passes, gray art is never persisted, no defect evidence. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.125.*`
- Previous (0.9.4.124): **False unimplemented markers corrected (CLI tracking follow-up).** The CLI verification + tracking found two comments still saying "later stage" after the S5 wiring (`src/command_line.h:9`, `gui/main.cpp:79-81`); implementation confirmed by parser tests + live runs (`--benchmark` end-to-end incl. default 3-mode GPU run, exit codes 0/1/2, fresh log-dir, empty folder), so comments only brought in line with reality. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.124.*`
- Previous (0.9.4.123): **View-mode flake root fix + PDBs shipped + one-click dump setup + product acceptance recheck.** (1) The baseline single re-snapshot comparison load-flaked 4x (post-build runs, always passing on rerun) - replaced with a bounded settle loop (10 attempts; genuine oscillation still fails). (2) `package_portable.ps1` copies both Release PDBs beside the exes (missing PDBs fail the package; portable ~44 MB -> ~90 MB). (3) New `scripts/enable_localdumps.ps1` for both images (Count 3, Type 1=mini; refusal path executed and verified; runbook linked). (4) All 18 runbook items judged: PASS = I-1/I-3/I-4/I-5, S-1/S-3/S-4/S-5/S-6, C-1/C-2(meaning)/C-4/C-6; field remains = I-2/I-6, S-2 edges, C-2(wording)/C-3(real data)/C-5/C-6(bulk); final NOT ACCEPTED stays. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.123.*`
- Previous (0.9.4.122): **External I/O off the right-click path.** Field report: right-clicking the file list briefly pauses the whole system (frozen mouse + playback continuing + no CPU hog). Full menu-path trace: the only external call at construction is `quickLookTarget()` (registry re-walk on every click while QuickLook is absent). No system-wide input-blocking means exist in the codebase and the menu path does zero GPU work, so the menu code cannot stop the OS cursor (the signature matches TDR/hook deadlock; the click is trigger context). Preemptive fix: 120 s negative cache on the registry walk only (path checks and pipe immediacy preserved, send path untouched). Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.122.*`
- Previous (0.9.4.121): **Detail-pane widening fixed.** Field report (group 280): right-pane widening + locked splitter on file selection, middle-list encroachment, post-scan-start loss of non-representative thumbs. Probe measurements: unwrapped similarity-tab label -> tab minimum 2034px -> right pane locked at 2038 (a separator-less path is one word, so wrap alone left 1812); seven value rows demanding minimum width; single-shot file-thumb requests with no retry (the middle had the catch-up pump; file list and preview did not). Fix: `simLabel_` wrap + `Ignored` + separator ZWSP (tooltip keeps the exact path), `wrapVal` for value rows, catch-up extended to the file visible window + preview. Result: tabPage2 2034->129, detailTabs 2038->344, right minimum 2038->592 (fixed content), request delta 3->6. Display only; engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.121.*`
- Previous (0.9.4.120): **GUI-less configure restored + badge-cost decision + product acceptance runbook.** (1) `msf_ui_detailed_log_test` moved from the upper tests block into the GUI tests block so `MSF_BUILD_GUI=OFF` + `MSF_BUILD_TESTS=ON` configures and builds the core tests only (98 registrations; GUI=ON unchanged at 123/124). (2) The badge full-content SHA-256 confirmation cost candidate (#2) is recorded **LOW PRIORITY** (~1.5 GiB per full scan ~2.2%, 2 candidates in the 06:40 field session with normal Load feel; a partial cap remains forbidden because it would reintroduce the B1 differing-tail mislabel). (3) Added `docs/architecture/product-acceptance-runbook.{ko,en}.md` for the final Search/Index/Comparison acceptance. Verdicts/storage/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.120.*`
- Previous (0.9.4.119): **Throughput display bases clarified.** The detailed-log summary now names the analysis-stage throughput ("throughput (analysis stage)") and the file line shows two labelled rates — overall = scanned/wall (how fast the scan ran) and new = analyzed/wall (`filesPerSec`) — replacing the single ambiguous value that read as "0.0 files/s" next to 177,781 scanned files. Trigger: the 0.9.4.118 field cross-check. JSON semantics, verdicts, engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.119.*`
- Previous (0.9.4.118): **Scan list churn removed.** The .117 field session log showed the same 9,057-row full rebuild repeating four times (16-20 s each: after Load, at scan start via `beginScan`, at scan end, and on a later apply) even though the group list was unchanged — `beginScan`/`scanFinished`/`onResults`/`scanFailed` all called `refreshGroupList()` with append=false and dropped the thumbnail cache. Fix: append-first (`refreshGroupList(true)`, prefix guard; identical list = no-op) on all four paths, and large appends (>300 rows) deferred via `GroupFillJob(append=true)` without clearing the pane. Verified by two new `group_fill_probe` scenarios with FAIL-first reproductions. Display-only; verdicts/schema/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.118.*`
- Previous (0.9.4.117): **Bulk result-apply stall removed.** A probe measured a synchronous 9,055-group `onResults` at 609.7 s (total GUI freeze; the field's Load stall). Causes: the tie sorting in `rebuildGroups` issued one backend FILE_META request per path on cache misses (ffprobe fallback per path on the loopback; 1,000 groups = 65.9 s), `fillPair`'s synchronous bulk fill, and `thumbCatchUpVisible` calling `visualItemRect` per row. Fix: cached-only `filePixels`, a `GroupFillJob` deferred fill above 800 rows (100 rows per event-loop turn, generation cancels, anchor restore, `groupFill done` log), a visible-window catch-up bound, and permanent `resultsApply`/`groupFill` stage logs. Display-only; verdicts/schema/protocol/engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.117.*`
- Previous (0.9.4.116): **Phantom group members from external deletes fixed + GUI auto-repair.** The scan reconciliation used `Database::remove()` (files row only), leaving the matches/thumbs of deleted files behind — they survived even rescans and kept showing as phantom group members (0-byte size, blank detail). Fix: `forgetRows` + `forgetNoTransaction` (cleanup inside the scan's transaction), `removePath` -> `forget`, and `cleanupMissingOnDisk` running automatically on Load and scan quick-load. See `docs/build-history/0.9.4.116.*`
- Previous (0.9.4.108): **Detailed-log summary header (search method + folder).** The detailed-log summary's top rows now show `검색 방법`/`Search method` — the record's `analyze.mode` (B/A/AB) mapped to the existing Stable/Fast/Auto labels, so old logs always show their own mode (unknown -> `-`) — and `검색 폴더`/`Search folder` (`meta.root`). Trigger: the 0.9.4.107 field run was requested as Auto but recorded Fast, invisible on screen. Display-only; engine/DB/schema/cache and kProtocol unchanged. See `docs/build-history/0.9.4.108.*`
- Previous (0.9.4.103): **Checked-first file actions + file-bar separator.** Copy/cut/move/recycle prefer the checked set (`actionFiles()`); open/reveal/paste unchanged. 1px separator after reveal. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.103.*`
- Previous (0.9.4.102): **Synchronous detail-form activation.** `detailForm_->activate()` right after adding rows (storm-proof committed geometry); tripwire fires on visible windows only. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.102.*`
- Previous (0.9.4.101): **Open-path detail sync.** The two double-click open paths set `currentFile_` silently; unified through `showFileDetails()` (set+refresh). engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.101.*`
- Previous (0.9.4.100): **Detail remote diagnostics + filename hardening.** `refreshDetail` logs one `detailAnomaly` line only on row-count divergence, collapsed/invisible form box, or unexpected tab. Name/path value labels pinned to `PlainText`. Backup rotation sorts numerically (newest safe at three-digit versions). engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.100.*`
- Previous (0.9.4.99): **Kind dropdown + reference-excluded marking + detail-blank fix.** Photo/video toggles become one `kindBox_` dropdown (Photos/Videos/All); group checkbox marks all but the reference image; `refreshDetail` rebuilds the form object instead of orphaning rows. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.99.*`
- Previous (0.9.4.98): **Test-button visibility setting.** Settings > General gains a `Show Test button` checkbox (default ON; order: Detailed Logs → CPU display → GPU acceleration → Test button → matching-verification mode). Toolbar visibility only; toggle state untouched. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.98.*`
- Previous (0.9.4.97): **Settings GPU rename + Load-thumbnail fix.** `monitorGpu` label becomes `모니터링 GPU가속` (function unchanged). `onThumbReady` paints the right file grid on arrival (same stale-drop contract); invalid-size thumb requests suppressed. Proven by measurement: a scan-free Load serves every request (`fetch ok`) — the missing paint was GUI-side. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.97.*`
- Previous (0.9.4.96): **resource-policy UI rework.** Preset combo is Maximum/High/Balanced/Minimum (Gaming renamed, 25/25 kept; Custom removed). CPU box is a read-only display toggled by `ui/showCpuPercent` (default OFF). GPU acceleration checkbox moved from the toolbar to Settings > General (`ui/gpuEnabled`, default ON; CPU-only forced-OFF preserved). Execution strategy trio and policy layer untouched. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.96.*`
- Previous (0.9.4.95): **summary-panel pair-verify counts + Stable-rescan measurement record.** Left summary gains a `Pair verify (total/confirmed)` row after dup files (`matches.candidates/pairs` from the finished telemetry, e.g. `19234 / 15193`); the finished-message contract is untouched. Measurement record `database-verification-benchmark` §7.2 preserves the 0.9.4.94 Stable rescan (80 of 177,581 changed, wall 980.6 s = walk 347 s + verify 592 s); Fast/Auto measurements follow the same format from §7.3. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.95.*`
- Previous (0.9.4.94): **completion-path dedup + scroll-jump fix.** `onResults` marks the scan rebuild done (`resultsApplied_`); `scanFinished` skips repeating it (cancelled scans still rebuild). Damaged detailed-log records report `detailLogParseFail` instead of vanishing silently. Middle grids move `Batched` -> `SinglePass` (a Batched `doItemsLayout` restarts batching and collapses the scrollbar maximum, clamping deep scroll positions); `refreshFileViews` restores the file scroll on same-group refills. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.94.*`
- Previous (0.9.4.93): **"Load" (index load-only) + popup separation.** The unused Refresh button becomes `📂 Load`: it loads the selected folder's stored index (files + pairs) without walking or analyzing, through a new `LOAD_INDEX` IPC command (`BackendSession::loadIndex` + `MediaSearchEngine::storedFiles`). Sort is forced to None and locked (`loadLockSort_`, released on the next scan); one press per load (`loading_` guard + disabled button) with a non-modal "Loading index list..." notice. The load notice is a SEPARATE popup from the finished-scan report popup (separate title/body); a load never shows "Writing search report". `requestThumb` no longer requires a scan worker, so disk thumbnails serve after a load. engine/DB/schema/cache unchanged. See `docs/build-history/0.9.4.93.*`
- Previous (0.9.4.92): **pair-verify DBV-1/DBV-2.** DBV-1: the image verify cache key is reduced to (path,size,modified) (zero file reads; verifyQuickHashReads/Bytes 27,486/364.3 MB -> 0). DBV-2: the verify buffer cache grows `kVerifyCacheMax` 32 -> 1024 (hit rate 50.4% -> 96.3%, verifyDecodes 27,240 -> 1,028). Standard-dataset before/after: wall 14,847 -> 6,974 ms (-53.0%), verify 10,493 -> 3,043 ms (-71.0%), groups 156,211 identical (verdicts unchanged). See `docs/build-history/0.9.4.92.*`, measurement `docs/architecture/database-verification-benchmark.*`
- Previous (0.9.4.91): **group sort "None" top/default + append-only list during a scan.** See `docs/build-history/0.9.4.91.*`
- Previous (0.9.4.89): **incremental dataset fingerprint.** A DB `content_hash` table (DB 1.0.6, additive) stores each file's full-content SHA-256 with its (size,modified); `computeDatasetFingerprint` reuses a stored hash when they match, so only changed/new files are re-hashed (25 min -> seconds). See `docs/build-history/0.9.4.89.*`
- Historical (0.9.4.82): **EXIF-rotated image WIC FlipRotator runaway removed.** The baseline scan report (177,120 images) showed 343-480 s slow files; probes proved they are EXIF orientation=6 12 MP images where the decoder-side `IWICBitmapFlipRotator` + Fant scaler makes one CopyPixels take ~151 s (22 ms unrotated). Orientation is moved after scaling (scale-first + software rotate), byte-identical to applying the WIC rotator to the scaled source and within +/-1 LSB of the old order. Engine 1.5.1 / DB 1.0.5 / schema 9 / cache 9 (DB/schema/cache unchanged). Unselected alternatives recorded in `docs/build-history/0.9.4.82.*`
- Historical (0.9.4.81): **selectable matching-verification modes + B 1000-slice.** Settings option "Matching verification": Stable (B default, post-scan global pass), Fast (A, restrict the final pass to pairs touching a changed file), Auto (A+B, also drop both-changed image pairs the live pass emitted). B windows the image/video/crop passes into 1000-file slices with per-window match checkpoints and an image-phase resume frontier (DB `analyze_frontier`). Log `scanAnalyzeMode=<B|A|AB>` / `analyzeSlice phase=<0|1|2> done/total` / `analyzeResume fromGroups=` plus detailed-log `analyze.mode`. Verdict/engine/DB versions unchanged (schema stays 9). Frontier resume covers the image phase only. See `docs/build-history/0.9.4.81.*`
- Historical (0.9.4.80): **analyze parallelism rework.** 16-worker cap removed, atomic group dispenser with group-ordered deterministic merge, `analyzeShards` shard-balance log line. See `docs/build-history/0.9.4.80.*`
- Historical (0.9.4.79): **index lifecycle management.** New `IndexJanitor`: removal only when the root is gone plus the scan record and the directory are both 7+ days stale; TestMode scratch uses the 7-day directory-mtime rule. Sweep runs once at scan start, never throws, never fails scans. Engine verdicts unchanged. See `docs/build-history/0.9.4.79.*`
- Historical (0.9.4.78): **scan tracing, watchdog, video cancel, supervisor finality.** `file_trace` table (admitted/started/finished, outcome; DB 1.0.5), 30s slow-file log, 10-minute watchdog diagnose with image-batch-only auto-cancel, cooperative video-build cancel, escalation reset on spawn, kill-exhausted latch, no respawn onto live backends, 3-strike health rule. Engine verdicts unchanged. See `docs/build-history/0.9.4.78.*`
- Historical (0.9.4.77): **non-ANSI filename fix.** Six narrow UTF-8 path sites (thumbnail quick-hash, verify key block, video identity, no-FFmpeg branch, scanner/monitor extension checks) moved to the wide path. Reproduced the 89% user-scan failure on 1,778 CP949-unmappable names; pre-fix regression run dies, post-fix passes. Verdict/schema/engine/DB versions unchanged. See `docs/build-history/0.9.4.77.*`
- Historical (0.9.4.76): **crash-frontier durability.** `processImageBatch`/`processVideoRange` entry checkpoints commit admission skeletons before heavy work; mid-batch kill/AV leaves fingerprint-0, not-failed rows for the next scan's pendingAnalysis retry. Test-only `MSF_TEST_THROW_BATCH` seam. Verdict/schema/engine/DB versions unchanged. See `docs/build-history/0.9.4.76.*`
- Historical v0.9.4.32 validation: `--version` 0.9.4.32 both trees exit 0; `--smoke` both trees exit 0; `verify_parity_test` 25 checks; `benchmark_schema_test` 29 checks `additive-read-confirmed`; `analyze_telemetry_test` 71 checks; `msf_shared_decode_probe --selfcheck` 14 checks; `--flips` forensic mode, decomp_mismatch=0
- v0.9.4.30 scope note: **user-policy consistency only, no scheduler or performance change.** `normalize_user_cpu_percent()` is the single 10–90 rule for the user-visible CPU value and Custom `ResourcePolicy.cpuPercent`; presets, `gpuPercent`, GPU ON/OFF, Adaptive Scheduler, `recommended_worker_count()`, and `recommended_gpu_batch_size()` are unchanged. The CPU setting has no QSettings persistence path, so no settings migration was needed
- Last completed v0.9.4.28 validation: `--version` 0.9.4.28; `verify_parity_test` 25 checks; `ui_translation_keys_test` 21 keys; `benchmark_schema_test` 29 checks `additive-read-confirmed`; `analyze_telemetry_test` 41 checks; D2 per-format A/B/C probe reporting HRESULT plus identical success/failure across all three paths
- D2 scope note: **measurement-only, no optimization, no production change.** `ImageDecoder::probeDecoderPaths` is a static helper reachable only from `msf_dataset_baseline`; the production `CreateDecoderFromFilename` call sites are untouched and `HandleStream` is wired into no product path. `schemaVersion` stays 9. Engine 1.5.0 / DB 1.0.3 / cache v9 unchanged. SSIM, threshold, candidate, grouping, verdict, cache, decode, resize, crop, mirror, CPU-fallback and CUDA semantics all unchanged
- D2 dataset note: TIFF 14 and ICO 12 were added to `images/format` from the MIT-licensed `image-rs/image` test fixtures, with source URLs recorded in `test_sample_img_vid/images/format/SOURCES.md`. Result: 3,347 files / 102,475,315 bytes, fingerprint `e8f8fa6ab0257f1e2b7d839b73ec14b1cc726695dac2efe79b55a13a13e2640a`. Because the dataset changed, D2 absolute totals are **not** directly comparable to D1 — only paired per-call and per-format results are
- D1 and D2 must not be compared directly: D1's `CreateDecoderFromFilename ≈ 2.6257 ms/call` includes the one-time codec DLL load, while D2 measured a warm state (~0.07–0.12 ms). The gap is a measurement-condition difference, **not** a performance improvement
- CPU-only validation: Release build PASS; **CTest 80/80 PASS**; CUDA disabled and CPU fallback verified
- D1 scope note: **root-cause measurement only, no optimization.** `createWicFactory` now records the previously discarded Factory2 HRESULT and counts attempts/successes/fallbacks; `probeOsFileOpen` times a plain `CreateFileW`+`CloseHandle` on the same path as a reference, excluded from `openMs`; open HRESULT failures recorded. The 3 `CoCreateInstance` sites are one helper with identical activation order and fallback condition. `schemaVersion` stays 9. Engine 1.5.0 / DB 1.0.3 / cache v9 unchanged. SSIM, threshold, candidate, grouping, verdict, cache, decode, resize, crop, mirror, CPU-fallback, CUDA semantics all unchanged

### D1 measured result — the two questions answered

```text
Factory2 attempts      25,898
Factory2 successes     25,898   100.00 %
Factory2 fallbacks          0     0.00 %
factory2 attemptMs    17,769.0 ms  0.6861 ms/attempt
fallback attemptMs          0.0 ms
split == factoryMs -> over 0.0000
```

`CLSID_WICImagingFactory2` succeeds on every call, so the fallback is dead code
in practice and the measured factory cost is one activation, not two. The
"wasted first attempt" hypothesis is refuted. The fallback stays as a portability
guard.

```text
CreateDecoderFromFilename  68,000.8 ms  2.6257 ms/call
OS CreateFileW reference    1,490.5 ms  0.0576 ms/call
WIC-specific remainder     66,510.3 ms  2.5682 ms/call  = 97.8 % of open
open HRESULT failures              0
```

The OS cost of opening the file is 2.2 % of `open`; 97.8 % is WIC's own decoder
construction. "file open" was a misleading name for this cost.

Candidates **deleted** by measurement: removing the Factory2 fallback (0
occurrences) and file handle/stream management (OS 2.2 %).

5 runs: mean 119,608.3 / median 120,346.2 / min 116,839.9 / max 121,273.4 /
range 4,433.5 ms (3.68 % of median). The `factory` difference vs D9d
(31,674.5 -> 17,769.0 ms) is a measurement difference from a double-counting bug
that this build fixed, recorded as neither regression nor improvement.

A pre-register stop condition earned its place here: the first implementation
reported `factoryMs = 235,023,895 ms` because the shared helper accumulates into
running totals and the call site re-added them each call. The
"split must reconstruct factoryMs" check caught it immediately.


### D9d measured result — what the decode region is made of

25,898 decode calls (12,949 `decode` + 12,949 `decodePreserveAspect`), 4.4654 ms
per call, `decodeTotalMs` 115,628.4:

| Sub-stage | Total ms | Share | ms/call |
|---|---:|---:|---:|
| **open** (`CreateDecoderFromFilename`) | 71,865.2 | **62.15 %** | 2.7749 |
| **factory** (WIC factory `CoCreateInstance`) | 31,674.5 | **27.39 %** | 1.2230 |
| copy (`CopyPixels`, contains the real decode) | 5,956.9 | 5.15 % | 0.2300 |
| comInit | 492.7 | 0.43 % | 0.0190 |
| resize (Fant) | 369.0 | 0.32 % | 0.0142 |
| convert | 311.7 | 0.27 % | 0.0120 |
| metadata (EXIF) | 194.0 | 0.17 % | 0.0075 |
| orient | 15.4 | 0.01 % | 0.0006 |
| **total** | **115,628.4** | 100 % | **4.4654** |

`open + factory` = 89.55 % of decode = **84.9 % of the whole expensive verify**.
WIC succeeded 25,898 times, 0 PGM fallbacks, 0 failures, 0 orientations applied.

Refuted with measurements, not left as opinions: `WICBitmapInterpolationModeFant`
0.32 %, EXIF skip 0.17 %, and the actual decompression itself 5.15 %.

### D9d cache mutex — not a bottleneck

```text
acquires 40,417   (27,468 lookups + 12,949 stores)
waitMs   8.4      0.0002 ms/acquire   wait share 10.38 %
holdMs  72.4      0.0018 ms/acquire   hold share 89.62 %
```

Total lock time is 80.8 ms, i.e. **0.07 % of decode**. Wait is never summed with
hold, because the verdict depends on their ratio. This closes the question D9c
could not answer and confirms D9c's `other` bucket (0.42 %) contains no hidden
contention.

`decodeSubSumMs` 110,879.4 vs `decodeTotalMs` 115,628.4 — the 4.1 % gap is
unmeasured code between the instrumented calls (allocation, `GetSize`, HRESULT
checks), reported rather than attributed to a stage. Read the stage shares, not
the absolute milliseconds: this is an instrumented build.


### D9c measured result — where the 8.564 ms goes

| Stage | Total ms | Share | ms / expensive verify |
|---|---:|---:|---:|
| **decode** | 111,621.7 | **94.90 %** | **8.1274** |
| key (2 stat + 64 KiB quick-hash read) | 4,421.9 | 3.76 % | 0.3220 |
| other (remainder) | 481.4 | 0.41 % | 0.0351 |
| **frame_ssim** | 645.2 | **0.55 %** | **0.0470** |
| crop / aspect (crop + resize together) | 201.9 | 0.17 % | 0.0147 |
| mirror flip | 188.7 | 0.16 % | 0.0137 |
| cache store | 42.9 | 0.04 % | 0.0031 |
| cache copy (hits) | 11.0 | 0.01 % | 0.0008 |
| **total** | **117,614.6** | 100 % | **8.564** |

`sum == verifyMs` exactly (overflow 0.0000 ms). Dataset fingerprint
`9b113848…4253c` (2,700 files, 36,007,560 bytes), cold index, 3 runs, AMD Ryzen 7
5800X3D / RTX 3080 Ti. Because this is an instrumented build, read the numbers
as a relative distribution, not a production performance claim.

This is the evidence for why D9b could not have succeeded: the whole scoring
path it optimized is 0.55 % of the cost, and decode is roughly 173x
`frame_ssim`.

Counters also expose two structural facts: each cache miss decodes the same
file **twice** (`verifyDecodes` 25,898 = 2 x 12,949, because `decode` and
`decodePreserveAspect` are both called on the same path), and cache hits still
rebuild the 64 KiB quick-hash key, which is 27,468 reads and 363.3 MB across the
run.

**D9b remains NOT ACCEPTED** and is not reclassified as a success.

- Source + compiled backup zips: **kept in the repository-root `backup/` folder, max 3 per kind, oldest recycled.** Current set: Source `MediaSimilarityFinder-v0.9.4.81-src.zip` (2.45 MB, 804 files verified byte-identical to GitHub HEAD `952e124`, 0 missing/0 mismatches); Compiled `MediaSimilarityFinder-v0.9.4.81-Portable-Windows-x64.zip` (43.88 MB, 86 entries, GUI + Backend exe present, `--smoke` PASS) — both regenerated after the B 1000-slice commit. Previous kind members: src `.79`/`.80`, portable `.78`/`.79`; `.77` portable recycled on 0.9.4.81. Additionally, a **pinned, non-rotating baseline** of the pre-mode code+docs (0.9.4.80) is preserved under `backup/Baseline Preservation/` (with `BASELINE.txt`). Session- and agent-independent long-term rule in AGENTS.md (root item 2, `src_unpacked` item 4)

### D9b measured result — Candidate B NOT ACCEPTED

| Metric | 0.9.4.24 D9a | 0.9.4.25 D9b | Verdict |
|---|---:|---:|---|
| verifyCalls | 158,020 | 158,020 | identical |
| expensive verifies | 13,734 | 13,734 | identical |
| verifyDecodeMisses | 12,949 | 12,949 | identical |
| verifyCacheHits | 14,519 | 14,519 | identical |
| verifyHitRate | 0.528579 | 0.528579 | identical |
| ssimEvals | 137,340 | 137,340 | identical |
| frameSsimEvals | 274,680 | 274,680 | identical |
| groups | 156,152 | 156,152 | identical |
| total verify ms | 109,142 / 117,291 | 110,717 | no reduction |
| ms / verify call | 0.69 ~ 0.74 | 0.7007 | unchanged |

**Not one counter changed** — verdict, grouping, and parity are all preserved,
and simultaneously this shows the optimized target was not the dominant cost.

Cause: `frame_ssim` runs 4,096 inner-loop iterations per call (20 calls =
81,920 ops) and that is essentially the whole cost. D9b cut
`centerCropResize` from 8,192 to 6,144 pixels, i.e. **2.3 % of the work**.
The duplication the hypothesis pointed at did not exist — the original
already computed each aspect buffer once outside the loop. D9a's own run-to-run
variation (7.5 %) is the same magnitude as the D9b observation, so it sits
inside measurement noise.

**Candidate A (candidate arrival reduction) remains deferred.** This failure
does not raise its relative priority, because what A touches is verdict semantics.


### D9a measured findings (RTX 3080 Ti, D8b dataset `9b113848…4253c`, cold index)

Analyze internal split (of 109,501 ms analyze):

| Stage | ms | Share | State |
| --- | --- | --- | --- |
| index | 3.2 | 0.00 % | measured |
| scan | 350.8 | 0.32 % | measured |
| **verify** | **109,142.3** | **99.67 %** | measured |
| video | 0.0 | 0.00 % | **not_measured** (no video in dataset) |

- `verifyCalls` 158,020 · `verifyDecodeMisses` 12,949 · `verifyCacheHits` 14,519
- **`verifyHitRate` 0.5286 — the "cache capacity 32 is the cause" hypothesis is REFUTED**
- `msPerVerifyCall` 0.69–0.74 ms · `ssimEvals` 137,340 · `frameSsimEvals` 274,680
- Internal consistency: `ssimEvals/10 == (misses+hits)/2 == 13,734` exactly
- Actual dominant structure: 158,020 calls reach the gate; ~91.3 % short-circuit
  at kFast, ~8.7 % (13,734) run decode+SSIM at ~8.5 ms each → 117 s. **The
  bottleneck is candidate-pair volume reaching the gate, not per-call cost.**
- Parity: `groups` 156,152 identical to 0.9.4.22; instrumented vs uninstrumented
  `verifyImagePair` returns a double-identical value
- Standard dataset: `test_sample_img_vid/` (generated, not committed) — fingerprint `9b1138489827804b24bdfb645e4b72c5a3ab3fa79b8b8ba1b2d5cd051614253c`, 2700 files, 36,007,560 bytes, 95 dirs, fingerprintVersion 1

### D8b measured findings (RTX 3080 Ti, 3 runs, cold index each)

| Item | D8a (60 files) | D8b (2700 files) |
| --- | --- | --- |
| walker maxDepth | 1 | **964 mean / 1076 max** (23.5 % of capacity) |
| walker blocked_ticks | 0 | **0** (capacity never bound) |
| walker starved_ticks | 0 | 0 |
| gpu_batch share of engine wall | 0.34 % | **0.026 %** |

Stage breakdown of engine wall (109,737 ms): `analyze` **98.62 %**,
walk 1.40 %, image stage 0.59 %, gpu batch 0.04 %.
**D3+D4 addressable ceiling: 0.044 %.** The real bottleneck is the final
matching/grouping stage, which Node D does not own.

- GUI execution evidence split (automation vs interactive): offscreen `--smoke` PASS on both trees; real windowed launch PASS (OS window handle + version title observed, process terminated cleanly); slot-path workflow automated PASS (`scan_workflow_test`); automated validation of human operation NOT_VALIDATED (environment limit) — development lead user-reports direct confirmation of run → search → report display in a real Windows session
- Windows build scripts: default `-BuildParallelism 1` avoids vcpkg `z-applocal` output-copy races; higher parallelism remains opt-in
- Build entry points: `scripts/build_windows_gpu.ps1` (canonical, clean `build-windows-gpu` tree) and `scripts/build_windows_cpu.ps1`; `scripts/build_windows_cuda.ps1` remains a deprecated alias path
- candidatePairs exhaustive correctness regression: PASS
- candidatePairs benchmark: PASS (environment-dependent timing; see build history)
- Bucket-heavy benchmark: PASS — 5k / 12,497,500 pairs; streaming ScanPipeline path avoids materializing candidate-pair vectors
- Last completed v0.9.2.63 Windows Qt6 GUI runtime: VERIFIED on Windows (MediaSimilarityFinder.exe --version exit 0 with Qt6\plugins deployed; windowed run not exercised in that validation session)
- NVIDIA CUDA runtime: VERIFIED on RTX 3080 Ti (Toolkit 13.4, sm_86; cuda_backend_test green, kernels unchanged)

See docs/build-history/0.9.4.24.ko.md and .en.md for the current 0.9.4.24 implementation changes. Official baseline: docs/build-history/0.9.2.32.ko.md and .en.md.

- Historical note: v0.9.4.13 was a GPT Fix and v0.9.4.14 established the missing validation.


## Node D0 / D1a status

- D0 baseline frozen at v0.9.4.14.
- v0.9.2.32 remains untouched.
- v0.9.4.15 is the first Node D1a implementation line.
- D1a is limited to the existing imageBatch synchronous boundary and existing BenchmarkRecorder telemetry.
- Scheduler share policy, Profile/Calibration, CUDA backend, video, similarity, DB/cache, and queue topology are unchanged.
- Transfer timing remains not_measured until backend-internal hooks exist; hashBatch elapsed time is not labeled as transfer time.
- v0.9.4.15 build/test validation is PENDING.










