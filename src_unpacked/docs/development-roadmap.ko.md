# Development Roadmap — 0.9.4 개발선

> **작업 시작 전 반드시 먼저 확인하십시오.**
> → [`docs/node-status-gate-matrix.ko.md`](node-status-gate-matrix.ko.md) — Node별 현재 상태/선행조건/판정/다음 Gate 통합 상태판.
> 이 문서는 방향의 권위 문서이고, 상태판은 현재 위치를 빠르게 찾는 진입점입니다.
> 상태판은 사실의 원본이 아니므로, 판정·수치가 다르면 **본 문서와 Progress/Build History가 맞습니다.**

## 문서 네이밍 및 구조 규칙

문서의 정식 이름·위치와 역할 분리는 `docs/document-naming.ko.md` / `.en.md`가 기준이다.

핵심 규칙:
- `development-roadmap.ko/.en.md`, `development-progress.ko/.en.md`는 고정 이름을 사용한다.
- Implementation Brief는 `<Node>-<topic>.ko.md` + `.en.md`를 사용한다.
- Build History는 `<version>.ko.md` + `.en.md`를 사용하며 이름을 바꾸지 않는다.
- Work Log는 `docs/worklog/<development-line>.ko.md` + `.en.md`로 개발선 단위로 누적한다. 버전 범위를 파일명에 넣지 않는다. **Performance / Tuning Experiment Index** 를 포함해 실험 계보와 살아 있는/기각된 후보를 연결한다.
- Architecture는 주제 중심 이름을 사용하고, 역사적 snapshot이 필요한 경우에만 버전 suffix를 허용한다.
- 새 문서/이동 시 KO/EN 쌍, 내부 링크, `STRUCTURE.md`, `llms.txt`를 함께 갱신한다.

자세한 규칙: [Document Naming and Structure Rules](document-naming.ko.md)

## 문서 계층

Roadmap과 세부 implementation brief는 역할을 분리합니다.

- **Roadmap**: 전체 방향, 의존관계, Node 경계, 변경 관리 규칙.
- **Progress**: 현재 실제 Node, blocker, 검증 상태, recovery history.
- **Implementation Brief**: 현재 활성 Node를 구현하기 위한 집중된 기술 계약. 단계별 범위, 경계, telemetry, 종료 조건을 기록합니다.
- **Build History**: 실제 버전에서 무엇을 변경했고 어떻게 검증했는지의 증거. 성능 실험의 **상세 수치·실행 조건·기각 근거·향후 재검토 조건**을 보존하는 곳이며, 성공 여부와 무관하게 모든 튜닝/프로파일링 실험을 기록한다.

현재 B/C/D 세부 문서:

- `docs/implementation-briefs/B-adaptive-scheduler.ko.md / .en.md`
- `docs/implementation-briefs/C-calibration-profile.ko.md / .en.md`
- `docs/implementation-briefs/D-pipeline-queue.ko.md / .en.md`

이 문서는 0.9.4 개발선의 상위 개발 방향과 실행 순서를 정의합니다.

핵심 원칙은 개발 단계와 빌드 번호를 분리하는 것입니다.

- A, B, C는 개발 방향과 의존관계입니다.
- B1, B2, B3은 현재 단계에서 발생한 문제의 진단·수정·회귀검증 분기입니다.
- 버전 번호는 단계에 미리 배정하지 않습니다.
- 검증된 코드 상태가 만들어질 때 실제 상황에 맞춰 0.9.4.0 → 0.9.4.1 → 0.9.4.2 → ... 순으로 증가합니다.
- 설계 방향은 Roadmap이, 실제 위치는 Progress가, 실제 코드와 테스트 증거는 build-history가 담당합니다.

## 개발 순서도

START
  |
  v
[A] Foundation / Terminology / Instrumentation
  |
  v
[B] Adaptive Scheduler
  |
  v
[C] Calibration / INI Performance Profile
  |
  v
[D] Pipeline / Queue Optimization
  |
  v
[I] Analyze / Matching Performance        <-- D8b 근거 이후 삽입 (Node I 참조)
  |
  v
[E] Adaptive Video Decode Planner          <-- 종결 (E-1/E-2/E-3 완료, E-3C/E-4 정리)
  |
  v
[F] Hardware Video Decode Backend
  |
  +--> NVIDIA NVDEC (이번 F의 유일한 조사·실험·구현 범위)
  |
  v
[G] Additional GPU Backends
  |
  +--> Vulkan
  +--> AMD HIP/ROCm
  +--> Intel Level Zero
  |
  v
[H] Regression / Stability / Performance Validation
  |
  v
NEXT DEVELOPMENT LINE

각 단계는 이전 단계의 종료 조건을 통과한 뒤 다음 단계로 이동합니다.


동시에 병렬로 존재하는 두 번째 트랙. 본선 Gate 에 의존하지 않고 검증/측정 계층만
담당한다 (2026-09-30 Benchmark Console 설계 확정 때 등록).

```text
START
  |
  v
[S0] 설계 확정 / pre-register
  |
  v
[S1] Console entry foundation
  |
  v
[S2] Run / Suite benchmark core
  |
  v
[S3] Benchmark storage isolation
  |
  v
[S4] GUI Detailed Logging                       <-- 현재 활성 (acceptance 미완료)
  |
  v
[S5] Console benchmark execution                <-- infra 완료, product benchmark 미실행
  |
  v
[S6] Data-mining automation / measurement gate  <-- 실측 미실행
  |
  v
[S7] Help / usability
  |
  v
[S8] Full verification / release gate
```

S 트랙 통합 계약은 `docs/implementation-briefs/S-validation-benchmark-track.{ko,en}.md`,
설계 권위는 `docs/architecture/benchmark-telemetry-roadmap.{ko,en}.md`,
현재 상태 1페이지는 `docs/node-status-gate-matrix.{ko,en}.md` 다.
단계별 상세 계약(S4/S5/S6)은 기존 `docs/implementation-briefs/S4-*`, `S5-*`, `S6-*` 를
그대로 유지하며, 통합 문서는 이를 대체하지 않는다.

## 문제 발생 시 분기

B에서 문제가 발생한 경우의 예:

[B]
 |
 +--> [B1] 재현 / 원인 분석
 |       |
 |       v
 |     [B2] 수정 / 보완
 |       |
 |       v
 |     [B3] 회귀검증
 |       |
 |       +---- 실패 ----> [B1]
 |       |
 |       +---- 통과 ----> [B]
 |
 v
[C]

공통적으로 A → A1 → A2 → A3 → A, B → B1 → B2 → B3 → B와 같은 구조를 사용합니다.

전체 방향을 바로 바꾸지 않고 현재 단계 안에서 원인 규명 → 수정 → 검증을 먼저 수행합니다. 구조적 문제가 확인되면 Roadmap과 Progress를 함께 변경합니다.

## Node A — Foundation / Terminology / Instrumentation

상위 GPU 명칭을 vendor-neutral하게 정리하고 GPU ON/OFF 정책, build naming, benchmark instrumentation의 공통 기반을 만듭니다.

주요 내용:
- GPU 수동 사용률 제어 제거
- CPU Resource Mode 유지
- MSF_ENABLE_GPU / MSF_GPU_BACKEND 준비
- build-windows-cpu / build-windows-gpu
- 현재 CUDA를 concrete backend로 유지
- CPU fallback 유지
- measured / not_measured / not_available / partial / failed / fallback 상태
- decodedFrames / sampledFrames 분리
- scheduler / queue / transfer / decoder 계측

종료 조건:
- 상위 GPU와 실제 backend 명칭이 분리됨
- GPU ON/OFF 구조 명확
- benchmark의 미측정=0 오해 제거
- CPU fallback 및 기본 회귀 테스트 통과

## Node B — Adaptive Scheduler

B는 **실효 처리능력 기반의 CPU/GPU 작업 배분 정책**을 담당합니다. 고정 50:50이 아니며 GPU utilization 자체를 최적화 목표로 삼지 않습니다.

세부 구현:
- `docs/implementation-briefs/B-adaptive-scheduler.ko.md`
- B1 최소 배분 → B2 throughput → B3 live load → B4 안정화 → B5 cost → B6 Resource Mode → B7 최종 gate

B의 경계는 "작업을 어디에 얼마나 배분할 것인가"이며 실제 queue/worker/pipeline 구현은 D에 둡니다.

## Node C — Calibration / INI Performance Profile

C는 기존 benchmark의 CalibrationTelemetry 기반을 재사용하면서 Performance Profile과 짧은 calibration lifecycle을 확장합니다.

핵심 경계:

- Profile은 다음 실행의 initial estimate입니다.
- Live runtime measurement가 항상 Profile보다 우선합니다.
- Profile identity가 맞지 않으면 재사용하지 않거나 confidence를 낮추고 재측정합니다.
- C는 B의 Scheduler policy를 바꾸지 않습니다.
- C는 D의 queue/worker topology와 F의 hardware decode 구현을 선행하지 않습니다.
- 아직 측정할 수 없는 항목은 not_measured / not_available / partial / failed / fallback 상태로 명시합니다.

설계 흐름:

```
Profile load
   ↓
identity / freshness check
   ↓
usable ───────────────→ initial estimate
   │                           ↓
   └→ short calibration → B Scheduler
                               ↓
                         live measurement
                               ↓
                    repeated deviation?
                               ↓
                    opportunistic calibration
```

세부 구현 계약:
- `docs/implementation-briefs/C-calibration-profile.ko.md`

단계:
- C1 Profile Foundation — INI model/store, identity, confidence, stale/invalid, atomic persistence, Scheduler initial-estimate interface
- C2 Initial Calibration — CPU/GPU fingerprint·batch, transfer/resize, CPU decode baseline, Profile creation, Scheduler initial estimate
- C3 Opportunistic Recalibration — runtime deviation, repeated trigger, candidate update, confidence
- C4 Calibration Gate — lifecycle, precedence, CPU/GPU parity, failure/partial state, persistence, regression

C1 이전에는 실제 calibration 실행을 구현하지 않습니다.

## Node D — Pipeline / Queue Optimization

D는 **신규 pipeline/queue 설계**입니다. Scheduler가 결정한 작업을 실제로 어떻게 흘려보낼지 담당하며 barrier, worker starvation, queue imbalance, transfer stall, 불필요한 serialization을 줄입니다.

첫 단계에서는 기존 구조를 크게 바꾸지 않고 관측성을 확보한 뒤 단계적으로 최적화합니다.

세부 구현:
- `docs/implementation-briefs/D-pipeline-queue.ko.md`

B와 D는 역할을 섞지 않습니다. B는 allocation policy, D는 execution pipeline입니다.

**Node D 결과 (0.9.4.22 기록):** D1a/D1b 관측, D2 barrier 검토, D3-Minimal
bounded walker queue, D4a 백엔드 내부 타이밍, D8a/D8b 재현+규모 dataset
완료. 2,700 파일 실측 기준 `walker maxDepth` 964/4096 · `blocked_ticks` 0,
GPU batch 는 엔진 wall 의 0.026 %. **D3+D4 addressable ceiling 은 0.044 %**
이므로 D4b overlap 과 Full D3 topology 는 가정이 아니라 근거로 보류한다.
D 는 구조를 만들었고, 남은 비용은 그 범위 밖에 있다.

## Node I — Analyze / Matching Performance

**변경 관리 기록 (Roadmap 자체 규칙에 따라 기재).**

1. **Progress 에 기록한 문제:** 0.9.4.22 시점 stage 분해에서 `analyze` 가
   엔진 wall 의 **98.62 %** 를 차지했고, walk 1.40 %, image stage 0.59 %,
   GPU batch 0.04 % 였다.
2. **기존 경로와 원인:** D 가 파이프라인 최적화를 계속할 것으로 기대했다.
   실측 결과 D 가 소유한 작업은 벽시계의 0.044 % 뿐이어서 기존 경로에
   여지가 없었다. 원인: 지배적 단계가 **어떤 노드도 소유하지 않았고**,
   그 단계는 최종 매칭/그룹화(`MediaPipeline::analyze`)로 D brief 범위 밖이
   의도된 설계였다.
3. **Roadmap 갱신:** D 와 E 사이에 Node I 삽입.
4. **양쪽(KO/EN)에 기록한 이유:** 병목은 실측된 것이지만 소유자가 없었다.
   소유자를 두지 않으면 100배 이상의 실측 격차가 있어도 0.9.4 라인에
   의미 있는 성능 작업이 남아 있지 않게 된다.
5. **새 경로로 계속.**

목표:
스캔을 지배하는 단계를 관측 가능하게 만든 뒤, 그 비용을 줄인다 —
단, 어떤 search verdict 도 바꾸지 않고.

범위:
- `analyze` 내부 stage 분해 (index build / candidate scan / image SSIM
  검증 / video temporal)
- verify 단계 카운터: 호출, 캐시 적중, 디코드 미스, SSIM 계산 횟수
- 위 분해로 원인이 식별된 **뒤에만** 그 단계 최적화

범위 밖:
- search verdict semantics, threshold, SSIM 알고리즘 정의
- D 가 이미 측정하고 보류한 항목

세부 구현:
- `docs/build-history/0.9.4.23.ko.md` / `.en.md` (D9a pre-register)

## Node E — Adaptive Video Decode Planner — **종결**

필요 이상으로 decode하는 비용을 줄입니다.

- planner: sequential / hybrid / sparse seek
- backend: Software FFmpeg / hardware decoder
- sampled frames / decoded frames
- seek count / latency
- decode throughput
- keyframe/GOP cost
- conversion / resize
- fallback

### 종결 상태 (0.9.4.42 기록 기준)

sparse seek는 **production 채택이 거부**되었고, 그 결과로 실제 효율화 성취는 없습니다.
결과는 "sequential 을 확정했다"입니다. 다만 이 노드에서 얻은 정확한 판정 기준과
검증 구조는 그대로 남습니다.

- E-1 / E-2 / E-3 완료
- **E-3C: 별도 roadmap Stage로 승격하지 않으며, F로 이관하지 않고 Node E 종결 범위에서 정리합니다.**
- **E-4: production integration + end-to-end validation 역시 Node E 종결 범위에서 정리합니다.**
  `ExactnessPolicy::RefuseAll` 로 sparse production path가 도달 불가능하므로,
  통합할 "성격의" 경로가 남아 있지 않습니다. E-4 를 sparse 재도입으로 읽어서는 안 됩니다.

### Node E 완료/종결 조건 (0.9.4.42 기준 충족)

1. production sequential decode 를 기준선으로 확정
2. sparse sampling 의 production exactness 확보 여부 검증
3. production baseline 과 실제 결과가 달라질 수 있음을 확인
4. sparse production adoption 거부
5. `ExactnessPolicy::RefuseAll` 유지
6. 관련 correctness 문제 수정 및 regression 검증 완료
7. 추가 sparse adoption 을 위한 증거가 없는 상태에서는 재도입하지 않음
8. 향후 재검토는 새로운 production-parity 증거가 확보된 경우에만 허용

**0.9.4.187 G2 갱신:** 생성 4K H.264/HEVC/AV1 패리티/fallback 증명과 기존 219/1,000 필드 동일 결과가 재검토용 새 증거 조건을 충족한다. 다만 이 사실만으로 Node E 종결을 해제하거나 sparse production을 승격하지 않는다. 별도 Gate/정책 검토가 필요하며, 검토 전까지 기본값은 `ExactnessPolicy::RefuseAll`/sequential을 유지한다. 근거: `docs/build-history/0.9.4.187.*`.

**0.9.4.193 G2 Gate/정책 검토(완료, 승격 없음):** 별도 검토는 HEVC/AV1 gate를 유지하고 H.264/전체 후보 검증을 opt-in 검증 전용(`MSF_VIDEO_SAMPLING=sparse-candidate`)으로 남기며 기본 `ExactnessPolicy::RefuseAll`/sequential 정책을 유지했다. 근거는 합성 4K 증거만 존재(원 E-3B 실제 파일 미복구), `GopConfidence::Known` 또는 검증된 production cost gate 부재, cache identity/exposure 결정 미완이다. 검토와 5회 cold 재측정은 `docs/build-history/G2-exact-sparse-gate-review.*`에 기록했고 재검토 조건도 그곳에 있다.

**E-4**: sparse production path 가 존재하지 않으므로 **별도의 sparse integration 단계로
수행하지 않고 Node E 종결에 흡수한다.**

**참고 사항**: E-3C 는 향후 F 의 architecture 설계에 참고가 될 수 있으나(참고만),
F 의 작업 항목으로는 이관하지 않습니다.

종결 판단의 근거와 재검토 조건은 `docs/build-history/0.9.4.42.*` 에 있습니다.
기존 E-2A/E-2B 의 exactness 수치는 **자기참조**였으므로 production exactness 근거로
재사용하지 않습니다.

## Node F — Hardware Video Decode Backend

우선 NVIDIA NVDEC을 실제 backend 후보로 연결합니다.

Software FFmpeg은 기준/폴백 경로로 유지하며 codec/profile/pixel-format/bit-depth/capability를 확인합니다. 초기화·seek·frame mapping·decode 실패는 파일 단위 fallback으로 처리합니다.

**이번 F 의 실제 조사·실험·구현 범위는 NVDEC 단일입니다.** 다른 hardware decode
backend 의 실제 조사와 검증은 이번 F 범위에 포함하지 않습니다.

다만 **architecture 는 NVIDIA 전용으로 고정하지 않습니다.** backend abstraction 은
향후 Intel/AMD 등 hardware decode backend 를 추가할 수 있는 방향을 고려합니다.
그 구현·검증은 **이번 F 의 범위가 아닙니다.**

**2026-10-25 순서 확정:** F-2 본통합(NVDEC production 포함 모든 HW 디코드 본통합)은 Vulkan 지원 완료 이후(1.0 이후)로 이동한다. F-1 계약(CONDITIONAL)과 F-2 금지는 그대로 유지된다. **2026-11-03 사용자 결정으로 일부 재개:** D3D11VA try-HW-fallback-SW를 0.9.4.170에서 채택 (이 PC의 NVDEC 실리콘을 그대로 구동; F-2 전체 본통합이 아니라 D3D11VA 경로에 한함). 네이티브 CUDA/NVDEC API와 비-NVIDIA 백엔드는 F-1 중단 유지. DirectX 네이티브(D3D12VA/MediaFoundation) 검토는 다음 빌드.

### F 진행 상태 (0.9.4.44 기준, F-1 결과는 0.9.4.43에서 확정)

- **F-1 Random-Access Safety Contract: `CONDITIONAL` / `PRODUCTION ADOPTION = NO`**
- **F-2 production integration 은 금지.** F-1 에서 **정상 조건(IDR-start fixture)에서도
  exactness 가 깨졌다**(IDR-start H.264 4개 중 2개 mismatch). 정확성이 확보되지 않은 상태에서
  production 통합으로 넘어가지 않는다.
- 확립된 계약:
  ```text
  RandomAccessSafe / RandomAccessUnsafe / RandomAccessUnknown
  Unsafe → CPU fallback,  Unknown → CPU fallback
  ```
- **핵심 규칙: structure(키프레임 시작)는 필요조건일 뿐 충분조건이 아니다.** 기록된
  exactness 증명이 있어야 `Safe` 이다. capability 와 safety 는 별도 축이다.
- 미확정 사항: 1360x808 mismatch 의 root cause(`INCONCLUSIVE`). 4K IDR-start H.264
  fixture 부재.
- 상세: `docs/build-history/0.9.4.43.*`, `docs/implementation-briefs/F-random-access-safety.*`

## Node G — Additional GPU Backends

abstraction이 안정화된 뒤 독립적으로 검토합니다.

- Vulkan
- AMD HIP/ROCm
- Intel Level Zero

실제 장비 검증 전에는 지원 완료로 표시하지 않습니다.

**2026-10-25 순서 확정:** 0.9.4.x는 CPU+CUDA 안정화에 집중한다(0.9.4.154에서 CPU 128/128·GPU 129/129 검증 완료). Node G(Vulkan 우선, HIP/ROCm·Level Zero 포함)는 1.0 라인에서 roadmap으로 진행한다. 하드웨어 디코드 본통합(F-2 포함)과 필요 라이브러리/SDK는 Vulkan 지원 완료 이후로 둔다. F-2 선행조건은 해제한다(F-2 자체 금지는 정확성 미확보로 유지).

## Node H — Regression / Stability / Performance Validation

CPU-only, GPU OFF, GPU ON/AUTO, low-end simulation, acceleration-not-beneficial, external CPU/GPU load, hardware decode success/fallback, mixed workload, cancellation/partial, accuracy parity, stability, cache compatibility를 함께 검증합니다.

최종 기준은 GPU utilization 하나가 아니라 정확성 + end-to-end throughput + fallback correctness + 안정성 + observability입니다.

## V — Video Content Matching / 동영상 콘텐츠 중복 판정 (제안 기능 Workstream)

**상태: PROPOSED / PRE-REGISTERED / DEFERRED.** V는 A→B→C→D→I→E→F→G→H 본선에 노드를 끼워 넣거나 Node E를 재개하는 작업이 아니다. 동영상 콘텐츠 판정 의미론과 검색 정책을 다루는 별도 제품 기능 workstream이다.

- 권위 설계: docs/architecture/video-similarity-search.{ko,en}.md
- 구현 예정서: docs/implementation-briefs/V-video-content-matching.{ko,en}.md
- 현재 Active Build Queue에 포함하지 않는다. XMP acceptance 및 S5 real-dataset benchmark 등 Progress의 기존 우선순위를 대체하지 않는다.
- 핵심 범위: 길이별 후보 모집단 분리, 전체 영상/부분 클립 검색 분리, 시작부/본편/역방향 엔딩 구조 탐색, 대표 프레임 예산, 시간 연속성·희귀 장면 기반 검증.
- GUI 범위: 설정 대화상자에 동영상 탭을 추가하고 **자동(권장)**을 기본값으로 제공한다. 사용자 지정에서는 숏폼 전체 구간 관찰 간격(권장 5초), 롱폼의 구조 경계/본편 정밀 관찰 간격(각 권장 5초, 선택된 국소 창에만 적용), 길이별 대표 프레임 예산과 불확실 후보 보강량을 조정한다. 중간 길이는 기존 cohort 자동 정책을 유지한다.
- Node E의 ExactnessPolicy::RefuseAll 및 production sparse-seek 거부를 그대로 유지한다. V의 새로운 콘텐츠 판정 기준은 기존 Node E의 decoder exactness Gate를 자동 해제하지 않는다.
- 첫 prototype은 기존 순차 디코드 경로 기준으로 정확도와 kept-frame 감소를 검증한다. 실제 decodedFrames 감소는 별도 decoder prototype의 exactness·cost Gate가 통과할 때만 주장한다.
- Partial-clip search는 기본 전체 중복 검색과 다른 별도 기능/색인으로 유지한다.
- 구현 순서: V0 데이터/정답 기준 → V1 후보 분리 → V2 구조 Probe → V3 대표 프레임 → V4 시간축 검증 → V5 GUI 동영상 설정 탭 → V6 별도 Partial-clip → V7 production adoption. GUI 탭은 V0~V4의 정확도·비용 Gate 이후에 노출한다.

## 버전 번호 규칙

Roadmap Node와 버전 번호는 같은 개념이 아닙니다.

Roadmap: A → B → C → D → I → E → F → G → H
순서(2026-10-25 확정): 0.9.4.x = CPU+CUDA 안정화 → H(CPU+CUDA 범위); 1.0 이후 = G(Vulkan 우선) → HW 본통합+라이브러리 → H HW 항목.
Version: 0.9.4.0 → 0.9.4.1 → 0.9.4.2 → 0.9.4.3 → ...

예를 들어 B 내부에서 B1/B2/B3 문제 해결을 거쳐 하나의 검증 상태가 만들어질 때 다음 버전으로 증가할 수 있습니다.

버전은 결과를 나타내고, Roadmap Node는 방향을 나타냅니다.

## 문서 역할

- development-roadmap.*: 전체 개발 방향과 순서도
- development-progress.*: 현재 단계와 문제 해결 상태
- build-history/*: 실제 버전의 코드 변경과 검증 결과
- architecture/*: 기술 영역별 상세 설계
- AGENTS.md: OpenCode 작업 규칙

OpenCode는 Roadmap과 Progress를 먼저 확인한 후 현재 단계의 상세 프롬프트를 적용합니다.

## 변경 관리

방향을 바꾸어야 할 정도의 문제가 생기면 Progress에 원인을 기록하고 Roadmap과 KO/EN 문서를 함께 수정합니다.


## 2026-10-03 설계 정정 — GUI 상세 로그 / CLI Benchmark

GUI 상세 로그와 CLI 개발 Benchmark는 서로 다른 목적의 기능이다.

GUI:
- 사용자 우선 Search/Update
- [상세 로그] = 실제 사용자 작업의 diagnostic telemetry
- Benchmark Run/Stop/Pause UI 없음
- AUTO / CPU / GPU-max = 사용자 실행 전략, 하나 선택
- Maximum / High / Balanced / Minimum = 별도 CPU Resource Policy (0.9.4.96부터 Gaming→Minimum 개명, Manual/Custom 삭제)

CLI:
- --benchmark = controlled development benchmark
- AUTO / CPU / GPU-max = 비교 실험군
- 기본 Suite = AUTO → CPU → GPU-max 파일 단위 실행
- pipeline / decoder / scheduler 개선을 동일 조건에서 비교

공통:
TelemetryRecorder
- UserDiagnostic ← GUI
- Benchmark ← CLI

Benchmark는 Telemetry를 사용할 수 있지만 Telemetry가 Benchmark는 아니다.

S0 → S1 → S2 → S3 → S4 GUI Detailed Logging → S5 Console Benchmark → S6 → S7 → S8

## 2026-10-04 — 현재 활성 작업

0.9.4.44는 회귀 기준선이며, S4 CLOSED 또는 S5 완료를 의미하지 않는다.

현재 작업 순서는 다음과 같다.

1. 구현된 Search / Index / Comparison production path의 제품 acceptance audit
2. 실제 GUI Search/Update -> [상세 로그] 생성·표시·저장 경로의 S4 functional acceptance
3. acceptance 통과 후 실제 dataset 기반 S5 AUTO / CPU / GPU-max benchmark
4. 이후 S6 controlled measurement gate

중요 경계:
- 현재 검색 엔진을 "미구현"으로 취급하지 않는다.
- acceptance 전에는 benchmark 수치를 최종 성능/정확성 근거로 사용하지 않는다.
- F-2 NVDEC production integration은 계속 금지한다.
- S6의 기존 측정 조건과 deferred 항목은 새 측정 전에 임의로 변경하지 않는다.

## Benchmark Console 최종 설계 보완 — 2026-09-30

기존 benchmark S0~S8 일정을 다음 최종 계약으로 보완한다.

- 파일 단위로 AUTO → CPU → GPU-max를 실행하고 파일별 결과를 즉시 저장한다.
- 분석용 중간 결과를 benchmark mode 사이에 공유하지 않는다.
- Ctrl+C 취소와 부분 결과 보존을 기본 지원한다.
- Console CPU resource는 기존 Maximum / High / Balanced / Minimum(10–90%) 정책을 재사용한다. 기본값은 Balanced(55%)로 권장한다.
- Balanced 결과를 선형 보간한 Maximum 값은 실제 benchmark 결과로 간주하지 않는다.
- Interactive Console 상단은 3줄 고정 정보 영역으로 압축하며 자동 줄바꿈하지 않는다.
- Target 경로가 길면 화면에서 middle ellipsis로 축약하고 JSON에는 원본을 저장한다.
- 상단에는 Target / Scope / IMG·VID 진행률 / Mode / CPU Resource / GPU / Distance / Suite ID / Build·Git 식별자를 우선 배치한다.
- 하단에는 CURRENT FILE의 파일명과 AUTO/CPU/GPU-max 상세 결과를 충분히 표시한다.
- 완료 이력은 파일당 한 줄의 compact form으로 누적한다.
- TTY와 non-interactive 출력은 분리하되 동일 journal/JSON을 사용한다.
- 기존 benchmark source/schema는 legacy baseline으로 영구 보존한다.

이 결정으로 S2는 benchmark execution + per-file journal contract, S5는 Console renderer + CLI execution을 담당한다.

