# MediaSimilarityFinder

## Current development version: **0.9.4.206** (engine 1.5.2, DB 1.0.6, cache 11, benchmark schema 9; CPU 146/146, GPU 147/147 CTest; official baseline 0.9.2.32; v0.9.4.206 adds three photo view sizes (medium 64/large 128/extra large 200) and icon-width-fitted group captions (extra large 256→200, 3 per row at QHD, `view_mode_probe` 333 checks, `ui_settings_test --tr-keys` 167); TemporalAnchorV3 is experimental opt-in, LegacyV3 is the default; Modern UI is the default with Classic selectable in Settings; G2 exact sparse 4K H.264/HEVC/AV1 parity/fallback proof recorded, default remains RefuseAll/sequential pending Gate review; G2 test probes PATH for encoder-capable FFmpeg; remaining dataset/validation scripts now use Recycle Bin-safe removal and D:\Temp\OpenCodeWork, build scripts retry once with --parallel 1 on the known z-applocal MSB3075 parallel failure, test fixture ffmpeg calls use captureSilent via tests/test_support.h, test scratch paths/cleanup use guarded testWorkRoot/removeTestPath helpers (D:\Temp\OpenCodeWork preferred), Modern QSS/palette/selection helpers live in gui/theme.h, MSVC builds at /W4 with zero project warnings, the G2 4K test covers rejection/cancel/beyond-EOF edge checks, and v0.9.4.205 fixes Modern explorer/file-view text colors (explicit palette text in QSS for light/dark themes) and themes the native title bar/dialogs via DWM for light and dark palettes (Classic restores default; `ui_usability_test` 107 checks), after v0.9.4.204 added 8 Modern-only color themes (Indigo default, System Sync following the Windows accent live, Midnight Dark, Tangerine, Emerald, Chili, GitHub Dark, VS Purple; Classic unchanged; `ui_usability_test` 105 checks, `ui_settings_test --tr-keys` 168 keys), after v0.9.4.203 added the size-adaptive hybrid icon for image/video duplicate search (`ui_usability_test` 91 checks), after v0.9.4.202 unified the app/backend icon across Task Manager, Explorer, window and tray (`ui_usability_test` 89 checks), after v0.9.4.201 added the broken image/video recovery option (default ON) with a non-blocking recommendation dialog, app-icon tray replacement, and icon concept review (`ui_usability_test` 87 checks), after v0.9.4.200 added the Modern UI round 2 (flat vector icon set, refreshed app/backend icons, toolbar grouping/spacing, border-only focus, clear Monitor/Test ON states, outlined Search Log; Classic retained; `ui_usability_test` 73 checks), after v0.9.4.199 added the Phase 1 accessibility pass (semantic tokens, readable tonal inactive selection, keyboard focus states, accessible names on icon-only controls, tabular numerals; `ui_usability_test` 51 checks) and v0.9.4.198 added `IconGridDelegate` to keep group-grid cells at the view's requested icon size (fixes List -> Large/Extra Large item overlap; `view_mode_probe` 326 checks), after v0.9.4.197 added forced-recovered partial-fingerprint files to the detailed-log report). Full history: `docs/build-history/` and `docs/version-index.md`; current state: `docs/state/current.en.md`.

> Session start: [`docs/llms.txt`](docs/llms.txt) → [`docs/state/current.en.md`](docs/state/current.en.md) · agent rules: [`../AGENTS.md`](../AGENTS.md), [`AGENTS.md`](AGENTS.md)

Windows 11 x64 media duplicate/similarity search engine under active CPU + GPU development; the current concrete GPU backend is NVIDIA CUDA.

### Current capabilities
- Incremental SQLite index with program-owned Index storage.
- Image/video fingerprinting and CandidateIndex acceleration.
- Fast CPU pHash (cached cosine tables, separable DCT, one-DCT normal+mirror pair) with NVIDIA CUDA backend and CPU fallback; the CUDA kernel carries the same 1e-7 near-zero snap, so CPU and GPU agree bit-exactly.
- Resident real-time folder monitor with foreground-workload protection.
- Horizontally mirrored image/video similarity detection.
- Persistent video fingerprint cache (v11: base frames plus per-frame crop hashes, policy-separated entries, 64-entry memory LRU).
- Image transformation-aware second-stage matching for center crops (4:3, 1:1, 9:16), including mirror variants, with SSIM grey-zone verification.
- Video temporal second-stage crop-aware comparison with parallel verification, dyadic sampling grids, and compare-time grid thinning.
- Large-scale exact CandidateIndex acceleration using a 4-part 16-bit multi-index with radius-2 enumeration for the normal D<=8 search range.
- Streaming Match delivery with optional full-result retention and configurable report-side match bounds.
- Search benchmark log: per-stage timings, per-file decode/hash costs, video time per play-minute and per GB, and 250 ms CPU/memory/GPU-duty sampling saved as a single JSON on completion or cancellation, with a summary popup.
- Portable Windows deployment: Qt platform plugins, FFmpeg tools, and matching VC++ runtime bundled beside the executable.
- Reveal in Explorer: reuses an already-open folder window when possible, otherwise opens a new one; group reference files keep highest similarity first and break ties by resolution, then size.
- Modern UI (default) with the original Classic UI selectable immediately under Settings > General (existing widgets, behavior and layout contracts preserved).
- Exact sparse 4K H.264/HEVC/AV1 parity/fallback proof (`video_sparse_4k_test`): generated 4K clips reach 100% executor pixel/timestamp parity; H.264 candidate-mode fingerprint identical; HEVC/AV1 explicit fallback telemetry; existing 219/1,000 sets remain field-identical. Default stays `ExactnessPolicy::RefuseAll`/sequential pending Gate review.

### CPU + GPU cooperative execution

MediaSimilarityFinder is explicitly designed to use CPU and GPU together. The GPU is an accelerator, not a replacement for the CPU path. CPU execution remains the stable reference/fallback path.

The approved resource-management direction is:

- Resource Mode: Maximum / High / Balanced / Minimum (renamed Gaming→Minimum in 0.9.4.96, Custom removed).
- Maximum/High/Balanced/Minimum define CPU resource policy (Minimum 25/25; direct user entry removed from the GUI, policy layer retained).
- GPU is controlled only by ON/OFF (Settings > General GPU acceleration switch).
- When GPU is ON, the user does not choose a GPU utilization percentage; the Adaptive GPU Scheduler determines GPU workload automatically.
- CPU/GPU work is not fixed at 50:50. Allocation follows measured capability, current system load, queue pressure, and data-transfer cost.
- CPU/GPU load caused by other applications is monitored at runtime and reflected in workload allocation.
- Initial hardware calibration/performance profiles are stored in INI for the next scan's starting estimate, while live runtime conditions take precedence.
- Low-end or inefficient GPUs can automatically converge toward CPU-heavy or CPU-only execution.
- Hardware video decode/NVDEC is an optional backend; failures must fall back safely to Software FFmpeg.

See [CPU/GPU Adaptive Resource Scheduling](docs/architecture/resource-scheduling.en.md) and [GPU Backend and Build Naming Roadmap](docs/architecture/gpu-backend-roadmap.en.md) for the detailed design and implementation order.

> Note: 0.9.4.0 implements the Node A foundation (GPU terminology/abstraction, GPU ON/OFF UI, build naming, benchmark instrumentation). The internal GPU cap is kept deprecated until the Node B Adaptive Scheduler replaces it; the INI performance profile arrives with Node C.

### Development numbering
- 0.9.1.x: CPU baseline
- 0.9.2.x: GPU and advanced search development
- 0.9.3.x: benchmark, packaging, and accuracy follow-ups
- 0.9.4.x: current development line covering Node A → B → C → D → I analysis/measurement
- 1.0.0: CPU + GPU complete target

Build history is maintained under docs/build-history/ in Korean and English; the 0.9.4.44 baseline has 101 GPU / 100 CPU CTest tests. Architecture documents are under docs/architecture/.


### Benchmark / Telemetry direction

0.9.4.x will redesign benchmarking together with the Adaptive Scheduler. The benchmark will record end-to-end time plus CPU/GPU/decoder throughput, scheduler decisions, calibration, backend selection, fallbacks, queue/transfer costs, and video-decode bottlenecks. Unmeasured values will not be encoded as zero.

See [Benchmark and Runtime Telemetry Roadmap](docs/architecture/benchmark-telemetry-roadmap.en.md).
