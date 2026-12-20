# 48x48 Video MSSIM GPU Batch Architecture

## Current structure

`video_similarity()` selects only Hamming-passing frame pairs per DTW row and scores them through `GpuBackend::ssimBatchPair()` on 48x48 MSSIM (max of normal and horizontal-flip). The full DTW matrix is never materialized on the GPU, so device memory scales with one row batch.

## Execution flow

1. Hamming similarity is computed first for each DTW row.
2. One A + one B 48x48 thumb per passing cell is packed (0.9.4.176: no duplicated A/B-normal/B-flip pairs).
3. Row batches of 8 or more go to the CUDA pair kernel, which computes normal and horizontally-flipped B 36-window MSSIM in one launch and returns `max(normal, flip)`.
4. Batch failure, unsupported CUDA, or rows smaller than 8 use the CPU `frame_ssim()` path.
5. SSIM never promotes a Hamming reject; the existing `0.4*Hamming + 0.6*SSIM` blend rule is unchanged.

## Concurrency and semantic preservation

- `ssimBatchPair()` calls are serialized by the `GpuBackend` mutex so concurrent temporal workers share one backend.
- Identical C1/C2 constants, window-averaging sums/order, and max(normal, flip) keep threshold semantics unchanged.
- `ssimBatch()` remains available for diagnostics and existing callers; `ssimBatchPair()` is the 0.9.4.176 video path.
- The `ScanPipeline` temporal stage and the `compareFingerprint()` live path share the same GPU backend.
- 0.9.4.159: DTW-row buffers (`hamming`/`ssim`/packing/`out`) are reused from a thread_local workspace (one per worker; math and order untouched). pHash staging is reserved once.
- 0.9.4.164: `gpuMs` wraps only the actual `ssimBatchPair` call (sub-threshold rows excluded). Small vs failed batches are attributed separately (`smallBatchPairs`/`failedBatchPairs`).
- 0.9.4.176: fused normal+flip kernel halves input upload/packing and kernel launches; host window buffer reuses a backend-resident vector.

## Limits

- Per-row DTW calls plus host/device transfer bound the gain on small candidate sets.
- CUDA kernels keep double precision for CPU parity; float/mixed precision is a separate parity-gated option.
- The engine verdict version is unchanged; this is an additive acceleration with no stored-pair revalidation.
