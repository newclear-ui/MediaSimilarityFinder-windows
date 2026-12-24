# 영상 GPU 해시 아키텍처

## 범위

`VideoFingerprintEngine::build()`의 32x32 샘플 프레임 pHash만 CUDA batch로 처리한다. FFmpeg 디코드와 96x96 crop fingerprint는 CPU 경로를 유지한다. temporal 검증의 MSSIM 단계는 0.9.3.14부터 GPU row-batch이며(`video-ssim-gpu.ko.md` 참조), crop temporal 점수 자체는 CPU다.

## 실행 흐름

1. 기존 샘플 계획으로 FFmpeg가 32x32 프레임을 디코드한다.
2. 저분산 필터를 통과한 프레임을 normal 32x32 입력 batch로 packing한다.
3. 공유 `GpuBackend`의 `hashBatchPair()`가 프레임당 한 번의 DCT로 normal/mirror pHash를 함께 계산한다(0.9.4.176: odd-horizontal 부호 반전, CPU `perceptual_hash_pair_32`와 동일, H2D/kernel/sync 2회를 1회로 대체).
4. CUDA 미지원, runtime 실패, 부분 batch 실패 시 해당 프레임은 기존 CPU `perceptual_hash_pair()`로 계산한다.
5. GPU 사용 영상 수, fallback 영상 수, GPU hash 시간은 Benchmark JSON에 기록한다.

## 동시성 및 의미 보존

- 여러 video worker가 하나의 backend를 공유하므로 `hashBatchPair()`/`hashBatch()` 호출을 mutex로 직렬화한다.
- GPU 호출은 hash 계산만 대체하며 샘플 timestamp, frame filter, mirror hash, crop hash, temporal 판정 규칙은 변경하지 않는다.
- GPU 경로가 실패해도 결과를 버리지 않고 CPU fallback으로 완료한다.
- 0.9.4.176: 입력 H2D 버퍼 1개(normal grayscale만; mirror batch 제거), pair kernel의 shared-memory median/hash buffer, host code 변경 없음; 정확한 parity는 `cuda_backend_test`가 고정한다.
- 0.9.4.176: 디코더 sweep은 샘플 프레임마다 `sws_getContext`/`sws_freeContext`를 반복하지 않고 sweep당 `SwsCache` 하나를 재사용한다(동일 픽셀, CPU 오버헤드 감소).

## 하드웨어 디코드 경로 (D3D11VA → CUDA, 1.0 이후 HW 단계용)

- D3D11VA가 현재 vcpkg FFmpeg에서 바로 동작한다(실측: H.264 → `pix_fmt: d3d11`, 90프레임·0에러·26.3x, 디바이스 메모리 유지). h264_d3d11va 래퍼는 없으나 SW 디코더의 get_format hwaccel 경로로 고정기능 디코더가 동작한다. 벤더 중립(Intel/AMD/NVIDIA).
- 0.9.4.176: vcpkg FFmpeg 9.0.2에 D3D12VA도 포함된다. `MSF_VIDEO_HW=d3d12va`로 `AV_HWDEVICE_TYPE_D3D12VA`/`AV_PIX_FMT_D3D12`를 opt-in 선택하며 기본값은 D3D11VA 유지. `video_hw_decode_test`가 H.264 픽스처에서 두 경로 모두 SW와 동일 지문임을 고정한다. 150파일 전체 처리량 비교는 미측정.
- 0.9.4.185: 타입별 적응형 영상 디코드. walk 완료 후 대기 동영상을 codec × short-side 해상도 버킷(`h264_hd`, `mpeg4_sd`, ...)으로 분류하고, 정책 없는 각 버킷의 대표 적격 파일(≥8초, short side ≥360px) 하나를 워커 시작 전에 최대 4초·3회 교대 HW/SW 측정(중앙값, 96/32 정확 패리티, HW ≥5% 빠름, HW가 한 번도 안 쓰이면 SW 버킷)한다. 결과와 마지막 스캔 실제 `files/hwFiles/hwDecodeMs/swDecodeMs`를 additive `[videoDecodeBuckets]`에 저장하며 하드웨어 identity/드라이버 불일치 시 재학습, tiny/short 파일은 정책을 결정하지 않는다. `.184` 전역 `[videoDecode]`는 레거시 fallback으로만 유지. 과거 219 cold 패리티 완전 동일(지문·crop·매치·점수 차이 0; 6버킷: H.264 52파일 HW, MPEG-4 167파일 SW), 최초 cold pre-scan/probe 오버헤드 추가; CPU 145/145, GPU 146/146. 속도 향상 주장 없음; engine/DB/schema/cache/판정 불변.
- 0.9.4.184: D3D11VA/SW 적응형 영상 디코드(AUTO + 프로파일 INI). additive `[videoDecode]` 프로파일 섹션(`PerformanceProfile`)과 스캔 단위 HW/SW probe: `MSF_VIDEO_HW` 미설정 시 첫 uncached 동영상의 최대 8초 구간에서 D3D11VA와 강제 SW의 open+decode+close를 측정하고 96×96/32×32 프레임·timestamp 일치 및 HW ≥5% 빠름을 요구한다. `gpuEnabled=false`는 SW 강제, 저장된 profile 재사용은 재probe 생략, 명시적 env override는 기존 동작 유지. 과거 219 cold 343.644→342.099 s(−0.45%, 단일 실행 변동; 전 필드·매치·점수 동일, probe HW 3.06× 빠름); 1,000 샘플 cold 931.702→917.062 s(−1.57%, 단일 실행 변동; 999 지문·필드 차이 0, 실패 `f0332.mp4` 동일, probe HW 1.60× 빠름). CPU 145/145, GPU 146/146. 기본값 D3D11VA/LegacyV3, engine/DB/schema/cache/판정 불변.
- 0.9.4.183: exact sparse/sample-only 후보 opt-in 검증. `framesAt96Plus32ExactSparse`의 target 정규화·실제 timestamp·EOF flush/drain·endpoint tolerance·cancel/error/NOPTS·landing 이전 keyframe 재시도를 보완하고 `MSF_VIDEO_SAMPLING=sparse-candidate` 검증 모드를 추가했다(기본은 `ExactnessPolicy::RefuseAll`/sequential 유지). 1,000 샘플 cold 931.702→410.044 s(55.990% 단축, 2.272×; decoded 1,500,383→633,064, 999 지문/후보 135/그룹 0/실패 `f0332.mp4` 동일); 과거 219 샘플 343.644→86.241 s(74.904% 단축, 3.985×; decoded 1,365,605→111,974=12.20× 감소, sparse accepted 219/0 rejected, 매치 132쌍·점수·지문 완전 동일). `.182` 영구 아카이브 추가(174·181·182). 기본값 D3D11VA/LegacyV3, engine/DB/schema/cache/판정 불변.
- 0.9.4.182: 크기 기준 LPT 동영상 디스패치. walk 중 변경 동영상 메타데이터를 모았다가(기존 `workers` 단위 skeleton/traceStart 체크포인트 유지) walk 입력 완료 후 `size` 내림차순·`path` 오름차순으로 정렬해 rolling window에 투입한다. 1,000 샘플 cold 930.785→931.702 s(+0.099%, 중립; 지문·후보 135/그룹 0 동일), 과거 219 샘플 413.332→343.644 s(16.860% 단축; videoStage 395,100→326,026 ms, 평균 동시 build 6.956→8.372/9; 매치·점수·지문 완전 동일). 장기 아카이브는 174·181만 유지(175~180 휴지통). 기본값 D3D11VA/LegacyV3, engine/DB/schema/cache/판정 불변.
- 0.9.4.180: 스캔 동영상 디스패치를 고정 wave join에서 rolling worker window로 교체하고 `--scan`에 `stages` 요약을 추가했다. 1,000 mp4 샘플 cold `.179` 1,017.569→`.180` 962.060 s(1.0577×; `.175` 대비 1.4000×), 999개 지문 동일, worker 점유 95.04%. 단계 분해상 decode sweep이 build의 99.855%(decode core 97.539%, hwDownload 2.436%, sws 0.025%, derive32 0.0004%)이고 fingerprint/crop/cache/DB/GPU 해시 합은 0.1% 미만, dataset fingerprint는 wall의 2.884%(27.731 s)다. 기본값 D3D11VA/LegacyV3 불변.
- 0.9.4.179: P3로 FFmpeg vcpkg에 `nvcodec`·`vulkan`을 추가하고 `MSF_VIDEO_HW=nvdec|vulkan` opt-in 경로를 확장했다(기본 D3D11VA 유지). 합성 5경로 패리티 통과. 필드 50개 검색 빌드+1225쌍 비교 총시간 SW 447.322→NVDEC 170.564 s(2.623×, 최고), D3D11VA 181.517 s, D3D12VA 176.874 s, Vulkan 199.272 s. HW 50/50, 지문 차이는 f07 2비트만, 1225쌍 점수 합 43.0569 동일. QSV/AMF는 장비 부재로 미검증.
- 0.9.4.178: temporal 검증의 GPU MSSIM은 행마다 `ssimBatchPair()`를 호출하지 않고 32행 블록의 후보를 최대 4096쌍 공유 배치로 묶어 호출한다(결과 역매핑, DP/통계/CPU fallback 동일). 12×14 400회 중앙값 329.71→103.27 ms(3.193×), DTW GPU 4.9277→2.0456 ms(2.409×). pinned host staging은 대용량 배치 이득 없음으로 보류.
- 0.9.4.177: `framesAt()`은 디코드 프레임이 실제 샘플 타임스탬프에 맞을 때까지 `av_hwframe_transfer_data`를 지연한다(버려지는 중간 프레임은 다운로드 안 함). 필드 f44 decoded 26,860 vs sampled 113. 단계 분리 `hwDownloadMs`(D3D11VA 4.24초 / D3D12VA 0.45초)와 `swsMs`를 additive `videos.*` 텔레메트리로 노출. D3D11 VideoProcessor 96×96 GPU 스케일 시험은 gray 평균절대차 10.44·최대 121·해시 불일치로 기각·제거.
- D3D11 → CUDA zero-copy 경로는 추가 SDK 없이 열려 있다(`cuGraphicsD3D11RegisterResource`, 설치된 툴킷의 `cuda.h`에 존재). D3D11VA 디코드 → D3D11 텍스처 → CUDA 등록 → 기존 pHash/SSIM 커널 직결.
- 디바이스 상주 전처리 수단은 NPP를 사용한다(툴킷 포함: `nppiResizeSqrPixel_8u_C1R`, `nppiNV12ToRGB_*`, `nppiFilterBoxBorder_8u_C1R`). CV-CUDA는 네이티브 Windows 미지원으로 제외한다.
- NV12의 Y plane은 곧 full-res gray이므로, 디바이스 파이프라인에서는 색변환 없이 Y plane → NPP 리사이즈(96→32) → 기존 커널로 직결된다.
- 외부 패턴: mpv `--hwdec=auto` 협상 사다리(네이티브 → copy-back → SW 폴백) + GPU 상주 프레임 렌더러 직결, Chromium 드라이버 blocklist + SW 폴백 + 진단. 우리 scheduler+fallback/capability 게이팅과 동형이다.
- 전제: HW 디코드 픽셀은 SW와 바이트가 다를 수 있어 채택 시 지문 parity 게이트(video_decode_parity_test 패턴) + F-1 exactness 재입증이 필요하다. 순서상 1.0 Vulkan 이후 HW 단계에서 진행한다(로드맵 Node G/F).

## 제한

- 작은 영상에서는 host/device 전송과 batch 준비 비용 때문에 속도 향상이 제한될 수 있다.
- 영상 디코드는 opt-in 하드웨어 경로(D3D11VA/D3D12VA/NVDEC/Vulkan)로 실행할 수 있으나 crop/temporal 검증은 아직 CPU이며, 디바이스 상주 전처리는 픽셀 패리티 문제로 미구현이다. QSV/AMF는 실장비 미검증이다.
