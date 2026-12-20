# Video GPU Hash Architecture

## Scope

Only the 32x32 sampled-frame pHash stage in `VideoFingerprintEngine::build()` uses CUDA batches. FFmpeg decoding and 96x96 crop fingerprints remain on the CPU path. The MSSIM stage of temporal verification has used a GPU row batch since 0.9.3.14 (see `video-ssim-gpu.en.md`); crop temporal scoring itself is CPU.

## Execution flow

1. FFmpeg decodes 32x32 frames using the existing sampling plan.
2. Frames that pass the low-variance filter are packed into normal 32x32 input batches.
3. The shared `GpuBackend::hashBatchPair()` calculates normal and mirrored pHash from one DCT per frame (0.9.4.176: odd-horizontal sign flip, matching CPU `perceptual_hash_pair_32`; replaces two H2D/kernel/sync rounds).
4. Unsupported CUDA, runtime failures, and failed partial batches fall back to the existing CPU `perceptual_hash_pair()` for those frames.
5. GPU-used videos, fallback videos, and GPU hash time are recorded in Benchmark JSON.

## Concurrency and semantic preservation

- Multiple video workers can share one backend, so `hashBatchPair()`/`hashBatch()` calls are serialized with a mutex.
- GPU replaces only hash calculation; sample timestamps, frame filtering, mirror hashes, crop hashes, and temporal-verification rules remain unchanged.
- GPU failure does not discard a fingerprint; the CPU fallback completes it.
- 0.9.4.176: one H2D input buffer (normal grayscale only; mirrored batch removed), shared-memory median/hash buffers in the pair kernel, and `refine` hosts unchanged; exact parity pinned by `cuda_backend_test`.
- 0.9.4.176: decoder sweep reuses one `SwsCache` context per sweep instead of `sws_getContext`/`sws_freeContext` per emitted frame (same pixels, lower CPU overhead).

## Hardware decode path (D3D11VA → CUDA, for the post-1.0 HW phase)

- D3D11VA works with the current vcpkg FFmpeg today (measured: H.264 → `pix_fmt: d3d11`, 90 frames, 0 errors, 26.3x, frames kept in device memory). No h264_d3d11va wrapper exists, but the fixed-function decoder engages through the SW decoder's get_format hwaccel path. Vendor-neutral (Intel/AMD/NVIDIA).
- 0.9.4.176: vcpkg FFmpeg 9.0.2 also carries D3D12VA. `MSF_VIDEO_HW=d3d12va` opts into `AV_HWDEVICE_TYPE_D3D12VA`/`AV_PIX_FMT_D3D12` while the default remains D3D11VA; `video_hw_decode_test` pins SW-identical fingerprints for both on the H.264 fixture. Full field throughput comparison is still unmeasured.
- 0.9.4.184: adaptive D3D11VA/SW video decode (AUTO + profile INI). Additive `[videoDecode]` profile section (`PerformanceProfile`) and scan-level HW/SW probe: with `MSF_VIDEO_HW` unset, D3D11VA and forced-SW open+decode+close are timed on up to 8 s of the first uncached video; 96×96/32×32 frames/timestamps must match and HW must be ≥5% faster. `gpuEnabled=false` forces SW; stored profile reuse avoids re-probing; explicit env overrides retain legacy behavior. Historical 219 cold 343.644→342.099 s (−0.45%, single-run variation; all fields/matches/scores identical, probe HW 3.06× faster); 1,000 sample cold 931.702→917.062 s (−1.57%, single-run variation; 999 fingerprints/fields diff 0, same `f0332.mp4` failure, probe HW 1.60× faster). CPU 145/145, GPU 146/146. Defaults D3D11VA/LegacyV3, engine/DB/schema/cache/verdicts unchanged.
- 0.9.4.183: exact sparse/sample-only candidate opt-in validation. Repaired `framesAt96Plus32ExactSparse` target normalization, actual timestamps, EOF flush/drain, endpoint tolerance, cancel/error/NOPTS, and landing retry from the previous keyframe; added `MSF_VIDEO_SAMPLING=sparse-candidate` validation mode (default remains `ExactnessPolicy::RefuseAll`/sequential). 1,000-sample cold 931.702→410.044 s (55.990% shorter, 2.272×; decoded 1,500,383→633,064, 999 fingerprints / 135 candidates / 0 groups / same `f0332.mp4` failure identical); historical 219-sample 343.644→86.241 s (74.904% shorter, 3.985×; decoded 1,365,605→111,974 = 12.20× fewer, sparse accepted 219/0 rejected, 132 matches / scores / fingerprints fully identical). Added `.182` to permanent archive (174/181/182). Defaults D3D11VA/LegacyV3, engine/DB/schema/cache/verdicts unchanged.
- 0.9.4.182: size-based LPT video dispatch. Collects changed-video metadata during the walk (keeping the existing `workers`-group skeleton/traceStart checkpoints), then sorts by descending `size`/ascending `path` after walk input completes and feeds the rolling window. 1,000-sample cold 930.785→931.702 s (+0.099%, neutral; fingerprints and 135 candidates / 0 groups identical); historical 219-sample 413.332→343.644 s (16.860% shorter; videoStage 395,100→326,026 ms, mean concurrent builds 6.956→8.372/9; matches, scores, and fingerprints fully identical). Long-term archive keeps only 174/181 (175-180 recycled). Defaults D3D11VA/LegacyV3, engine/DB/schema/cache/verdicts unchanged.
- 0.9.4.180: replaced fixed-wave video dispatch with a rolling worker window and added the `--scan` `stages` summary. 1,000 mp4 sample cold `.179` 1,017.569→`.180` 962.060 s (1.0577×; 1.4000× vs `.175`), 999 fingerprints identical, worker occupancy 95.04%. Stage split: decode sweep is 99.855% of build (decode core 97.539%, hwDownload 2.436%, sws 0.025%, derive32 0.0004%); fingerprint/crop/cache/DB/GPU hash together are under 0.1%; dataset fingerprint is 2.884% of wall (27.731 s). D3D11VA/LegacyV3 defaults unchanged.
- 0.9.4.179: P3 added `nvcodec`/`vulkan` FFmpeg vcpkg features and `MSF_VIDEO_HW=nvdec|vulkan` opt-in paths (D3D11VA default unchanged). Five-path synthetic parity passed. Field-50 fingerprint build + 1225-pair comparison total SW 447.322→NVDEC 170.564 s (2.623×, best), D3D11VA 181.517 s, D3D12VA 176.874 s, Vulkan 199.272 s. HW 50/50, only f07 differs (2 bits), 1225-pair score sum 43.0569 identical. QSV/AMF unmeasured (hardware absent).
- 0.9.4.178: GPU MSSIM in temporal verification no longer calls `ssimBatchPair()` per row; candidates from 32-row blocks are coalesced into shared batches of at most 4096 pairs (results remapped, DP/accounting/CPU fallback unchanged). 12×14 400-iteration median 329.71→103.27 ms (3.193×), DTW GPU 4.9277→2.0456 ms (2.409×). Pinned host staging deferred for no large-batch gain.
- 0.9.4.177: `framesAt()` defers `av_hwframe_transfer_data` until a decoded frame actually matches a sample target (intermediate discarded frames never download); field f44 decoded 26,860 vs sampled 113. Stage split `hwDownloadMs` (D3D11VA 4.24 s / D3D12VA 0.45 s) and `swsMs` exposed via additive `videos.*` telemetry. D3D11 VideoProcessor 96×96 GPU scale trial produced mean abs diff 10.44 / max 121 gray and hash mismatch, so it was rejected and removed.
- The D3D11 → CUDA zero-copy path is open with no extra SDK (`cuGraphicsD3D11RegisterResource`, present in the installed toolkit's `cuda.h`). D3D11VA decode → D3D11 texture → CUDA registration → straight into the existing pHash/SSIM kernels.
- NPP is the on-device preprocessing vehicle (ships with the toolkit: `nppiResizeSqrPixel_8u_C1R`, `nppiNV12ToRGB_*`, `nppiFilterBoxBorder_8u_C1R`). CV-CUDA is excluded for lack of native Windows support.
- NV12's Y plane is itself the full-res gray image, so a device pipeline goes Y plane → NPP resize (96→32) → existing kernels with no color conversion.
- External patterns: mpv's `--hwdec=auto` negotiation ladder (native → copy-back → SW fallback) + on-GPU frames fed to the renderer; Chromium driver blocklists + SW fallback + diagnostics. Isomorphic to our scheduler+fallback/capability gating.
- Preconditions: HW-decoded pixels may differ byte-wise from SW, so adoption needs the fingerprint parity gate (video_decode_parity_test pattern) + F-1 exactness re-proof. Proceeds in the post-1.0 HW phase after Vulkan (roadmap Nodes G/F).

## Limits

- Small videos may see limited speedup because of host/device transfer and batch preparation overhead.
- Video decoding can run through opt-in hardware paths (D3D11VA/D3D12VA/NVDEC/Vulkan), but crop/temporal verification is still CPU-bound and device-resident preprocessing remains unimplemented due to pixel parity; QSV/AMF are unmeasured on real hardware.
