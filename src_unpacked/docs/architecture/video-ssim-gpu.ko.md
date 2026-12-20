# 영상 48x48 MSSIM GPU batch 구조

## 현재 구조

`video_similarity()`는 DTW 각 행에서 Hamming gate를 통과한 frame pair만 골라 `GpuBackend::ssimBatchPair()`로 48x48 MSSIM을 계산한다. 전체 DTW 행렬을 GPU에 만들지 않으므로 메모리 사용은 행 단위 batch에 비례한다.

## 실행 흐름

1. 각 DTW 행에서 Hamming 유사도를 먼저 계산한다.
2. gate 통과 pair의 A/B `thumb48`를 각각 한 번씩만 packing한다(0.9.4.176: A/B-normal/B-flip 중복 제거).
3. 행 batch 크기가 8 이상이면 CUDA pair kernel이 normal 및 수평 반전 B의 36개 8x8 window MSSIM을 한 launch에서 계산하고 `max(normal, flip)`을 반환한다.
4. batch 실패, CUDA 미지원, 8 미만 소규모 행은 `frame_ssim()` CPU 경로로 계산한다.
5. SSIM은 Hamming reject를 승격시키지 않으며, 기존 `0.4*Hamming + 0.6*SSIM` blend 규칙을 그대로 사용한다.

## 동시성 및 의미 보존

- `ssimBatchPair()` 호출은 `GpuBackend` mutex로 직렬화해 여러 temporal worker가 backend를 공유한다.
- CPU와 동일한 C1/C2 상수·window 합산 순서·max(normal, flip) 규칙을 사용하므로 판정 임계값 의미가 바뀌지 않는다.
- `ssimBatch()`는 진단 및 기존 호출용으로 유지하고, 0.9.4.176 영상 경로는 `ssimBatchPair()`를 사용한다.
- `ScanPipeline` temporal 검증과 `compareFingerprint()` live 경로가 같은 GPU backend를 공유한다.
- 0.9.4.159: DTW 행 버퍼(`hamming`/`ssim`/packing/`out`)는 thread_local workspace에서 재사용한다(worker당 1개, 수식·순서 불변). pHash 스테이징도 1회 reserve한다.
- 0.9.4.164: `gpuMs`는 실제 `ssimBatchPair` 호출 구간만 측정한다(게이트 탈락 행의 packing 시간 제외). 미달 배치와 실패 배치는 `smallBatchPairs`/`failedBatchPairs`로 분리 집계한다.
- 0.9.4.176: normal+flip 융합 kernel로 입력 upload/packing과 kernel launch를 절반으로 줄이고, host window buffer는 backend 내부 vector를 재사용한다.

## 제한

- DTW 행 단위 호출과 host/device 전송 비용 때문에 작은 후보군에서는 이득이 제한된다.
- CUDA kernel은 CPU parity를 위해 double 정밀도를 유지한다. float/mixed precision은 별도 parity gate가 필요한 선택지다.
- 엔진 판정 버전은 그대로이며, 저장 쌍 재검증이 필요 없는 additive 가속이다.
