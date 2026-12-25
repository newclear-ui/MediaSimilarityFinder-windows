# G2 Exact Sparse Gate / 정책 검토

- 날짜: 2026-12-26
- 기준 버전: `0.9.4.193` (문서 전용 결정 기록; 제품 코드·정책·engine·DB·schema·cache·판정 변경 없음)
- 검토 ID: `G2-GATE-193`
- 근거 출처: `0.9.4.183`, `0.9.4.187`, `0.9.4.193` build-history와 `.193` 5회 cold 재측정
- 범위: `0.9.4.187`가 요청한 G2 후속 Gate/정책 검토

## 1. 결정 요약

| `.187`의 질문 | 결정 |
|---|---|
| (a) HEVC/AV1 codec gate를 해제할 것인가? | **아니오 — 유지.** HEVC는 `SequentialPreferred` / `HEVCFallback`, AV1은 `SparseSeekUnavailable` / `SparseUnsupported`를 유지한다. |
| (b) H.264/전체 후보 검증을 production planner/cost gate에 연결할 것인가? | **아니오 — validation-only opt-in 유지.** `MSF_VIDEO_SAMPLING=sparse-candidate`는 명시적 검증 스위치로 남는다. 기본 planner 경로는 off/sequential이다. |
| (c) 기본 `ExactnessPolicy::RefuseAll` / sequential 정책을 승격할 것인가? | **아니오 — 유지.** 기본 production 스캔은 sequential을 유지한다. |
| 검토 후 기본 정책 | `ExactnessPolicy::RefuseAll` / sequential. production sparse seek는 계속 거부(`NOT ACCEPTED` 판정 유지). |
| Gate 검토 상태 | **COMPLETE — 승격 없음; 기본 정책과 HEVC/AV1 gate 유지.** |

이 검토는 기존 판정이나 정책을 **승격하지 않는다**. G2 증명 이후 수행한 정책 검토의 완료를
기록하고 "별도 Gate/정책 검토 대기" 큐 항목을 닫는다. 이 기록으로 소스 코드는 변경되지 않았다.

## 2. 검토한 근거

### 2.1 G2 4K 증명 (0.9.4.187, 0.9.4.193 CPU/GPU CTest 재검증)

- `video_sparse_4k_test`는 4K 30fps 4초 H.264(8-bit), HEVC(10-bit, open-GOP), AV1(10-bit)
  클립을 생성하고 157 checks(`.187`의 149개 + `.190`의 거부/취소/EOF 경계 8개)를 검증한다:
  executor 96x96/32x32 pixel·timestamp의 sequential 대비 100% 일치(기본 HW-first와 강제 SW),
  fingerprint-engine 및 실제 `MediaSearchEngine::scan`의 fingerprint/anchor 일치, HEVC/AV1
  명시적 fallback telemetry(`HEVCFallback`, `SparseUnsupported`), 출력 초기화 거부 경로.
- `.193` CPU/GPU 전체 CTest 146/146, 147/147 PASS. `video_sparse_4k_test` 포함(CPU 50.38 s,
  GPU 46.73 s; 로컬 SKIP 없음).
- `.187` 기존 219/1,000 sparse-candidate 실행은 default/이전 DB와 필드 완전 일치(모든 `size`,
  fingerprint, mirror, 6 crops, kind, duration, `analysis_failed` 차이 0; candidate/group/failure
  카운터 동일).

### 2.2 5회 cold 재측정 (0.9.4.193, 이번 검토)

- 데이터셋: historical 219-sample `D:\Temp\OpenCodeWork\msf_hist_eval\media`
  (18,476,954,712 B, fingerprint `7b5dbc93082dfb96513a3e2fedc0c070ef395fe1016ca014e4b3953e0588600c`).
- 방법: 실행마다 깨끗한 portable 복사본(`.193` stage)과 새 index 사용,
  `--scan <dataset> --media videos`, 기본 환경 vs `MSF_VIDEO_SAMPLING=sparse-candidate`,
  각 5회를 ABBA 방식으로 교차(D/S, S/D, D/S, S/D, D/S). 외부 wall은 프로세스 주변에서 측정,
  telemetry는 `stages ...` 줄에서 파싱.
- 결과:

| 지표 (ms, 별도 표기 없으면 ms) | Default: median (min–max; range) | Sparse-candidate: median (min–max; range) | 비율 / 비고 |
|---|---:|---:|---|
| 외부 wall | 348,793.966 (346,001.110–367,750.659; 21,749.549) | 96,222.982 (95,274.712–97,047.916; 1,773.204) | 3.6249×; 절감 252,570.984 ms (72.41%) |
| 외부 mean | 352,177.492 | 96,198.130 | — |
| Telemetry `wallMs` | 348,090.833 (345,305.150–365,478.190; 20,173.040) | 95,470.488 (94,569.000–96,267.721; 1,698.721) | — |
| `walkMs` | 331,057.747 (328,283.482–348,501.641; 20,218.159) | 78,268.178 (76,888.518–78,382.506; 1,493.988) | — |
| `videoStageMs` | 322,301.202 (318,547.657–337,607.010; 19,059.353) | 68,298.787 (66,436.699–69,741.840; 3,305.141) | — |
| `videoBuildMs` 합 | 2,683,717.957 (2,618,272.539–2,863,275.267; 245,002.728) | 611,487.003 (594,772.882–624,780.538; 30,007.656) | — |
| `videoDecodeMs` | 2,682,144.732 (2,616,701.998–2,861,360.737; 244,658.739) | 610,108.181 (593,296.896–621,542.389; 28,245.493) | — |
| `videoDecodedFrames` | 1,365,605 (5회 모두; range 0) | 111,974 (5회 모두; range 0) | 12.1957× 적음 |
| `videoSampledFrames` / `videoKeptFrames` | 6,149 / 1,621 (5회 모두) | 6,149 / 1,621 (5회 모두) | 동일 |
| `videoHwFiles` | 52 (min 42, max 52; 1회 42) | 52 (5회 모두) | default 1회 SW probe 변동; 모든 필드·카운터 동일 |
| `datasetFingerprintMs` | 17,027.805 (16,967.337–17,450.624; 483.287) | 17,690.585 (17,208.592–17,925.649; 717.057) | — |

- 10회 실행 모두 exit 0, `scanned=219 added=219 analyzed=219 failed=0 candidates=169 groups=132 indexedVideos=219 videoCandidatePairs=169`.
- parity: 219개 `files` 행(15개 컬럼 전체)의 SHA-256 행 digest가 10회 모두
  `579e5263179e42aa290de4625ebc133ecbadbb057283ff0d1fc7d0e2350c37bc`로 동일하며,
  `.187` sparse 참조 DB `g2_187_hist_run`(219행)과도 같은 digest다.
- default 외부 편차(range 21.7초)는 `walkMs` 편차(range 20.2초)가 주도했고 sparse-candidate
  외부 range는 1.77초다. 측정된 3.6249× 비율은 validation-mode 근거이며 production 기본
  성능 주장이 아니다. default 1회에서 `videoHwFiles=42`(52 대신)가 기록됐으나 지문·카운터는
  모두 동일했다(타입별 probe 변동). parity에는 영향이 없다.

### 2.3 코드/정책 검사

- `sparseCandidateGate(codec)`는 validation 모드에서 HEVC/AV1이 아닌 codec(H.264/MPEG-4/기타
  알려진 codec)만 허용한다. HEVC는 `SequentialPreferred`/`HEVCFallback`, AV1은
  `SparseSeekUnavailable`/`SparseUnsupported`를 반환한다.
- `planSampling()`은 `codecUnsupported`/`codecExactnessBlocked`이면 sparse를 거부하고,
  GOP confidence가 `Known`이 아니거나 `canExactSparseSeek()`가 false이면 거부한다.
  `canExactSparseSeek()`는 `ExactnessPolicy::AllowVerified`를 요구한다(기본값 `RefuseAll`).
- production `VideoFingerprintEngine::build()`는 `MSF_VIDEO_SAMPLING`이 정확히
  `sparse-candidate`일 때만 candidate 분기에 들어간다. 변수가 없으면 planner가 off이고
  sequential sweep이 실행된다. `adaptive`/`forced-sparse`에서도 기본 `RefuseAll` 정책이
  sparse 선택을 막는다.
- 현재 production 스캔 경로는 container index에서 `GopConfidence::Estimated`(또는
  `Unavailable`)만 제공하며 `Known`을 만들지 않는다. 따라서 `AllowVerified`만 바꿔도
  planner는 sparse를 선택하지 않으며, 검증된 cost gate/`Known` 증거 경로가 아직 없다.
  candidate 모드는 검증 측정을 위해 모든 적격 파일에서 의도적으로 planner 비용 결정을
  우회한다.

### 2.4 여전히 유효한 E-3B/G2 한계

- 원래 E-3B 실제 라이브러리 4K H.264 반례 파일은 보존되지 않아 재시험하지 못했다. G2의 4K
  근거는 합성 `testsrc2` 클립이다.
- HEVC는 이전 1080p exactness 실패(E-3A)가 있다. 합성 4K open-GOP 클립 일치는 일반 실제
  라이브러리 HEVC의 landing/seek exactness를 증명하지 않는다.
- AV1 sparse exactness는 생성 클립 일치만 있고 production 증명은 없다.
- candidate 모드는 default 경로와 cache identity를 공유하므로 validation-only로 남는다.
  production index에 섞어 쓰는 것은 허용되지 않는다.
- 내장/저성능 GPU 검증은 계속 DEFERRED(추가 GPU 없음, 2026-12-21 사용자 결정). NVDEC
  production 채택은 **NO**(F-1 CONDITIONAL) 유지.

## 3. 정책 결정과 근거

1. **HEVC/AV1 gate 유지** — G2 생성 클립은 executor/gate 동작과 명시적 fallback telemetry를
   증명할 뿐, codec 전반의 production parity를 증명하지 않는다. gate를 해제하면 기록된
   E-3A HEVC 실패와 AV1 증명 부재에 반한다.
2. **H.264 후보 검증은 opt-in 유지** — G2 증명은 opt-in 검증 경로(와 219/1,000 parity)를
   뒷받침하지만, production planner에는 `GopConfidence::Known` 증거나 검증된 cost gate가 없다.
   candidate 모드는 비용 선택을 의도적으로 우회한다. 기본값으로 승격하면 보수적 gate의
   계약을 충족하지 못한 채 해제하게 된다.
3. **기본 `ExactnessPolicy::RefuseAll`/sequential 유지** — 기본 승격에는 실제 라이브러리 4K
   parity(원 E-3B 파일 복구 시 포함), cost gate 연결, 수용 데이터셋의 5회 cold 통계,
   cache identity/exposure 결정이 필요하다. 현재 증거는 이 조건을 충족하지 않는다.
4. **판정 변경 없음** — Node E closure와 sparse seek `NOT ACCEPTED` 판정은 유지된다.
   `sparse-candidate` validation-mode PASS(`.183`/`.187`)와 G2 proof 상태도 유지된다.

## 4. 재검토 조건 (승격 전 필수)

1. 실제 라이브러리 4K H.264(가능하면 원 E-3B 파일)와 실제 라이브러리 4K HEVC/AV1을
   sequential 대비 sparse pixel/timestamp/fingerprint parity로 재시험한다.
2. `GopConfidence::Known`(packet key flag와 decoded I-frame 상호 확인) 또는 측정 기반 cost
   gate를 만들고, sparse가 더 싸지 않은 long-GOP/소수 sample 파일에서 sequential fallback을
   증명한다.
3. 수용 데이터셋(실제 라이브러리 4K와 혼합 codec 포함)에서 5회 cold 통계
   (median/min/max/range)를 수집하고 매 실행 parity를 확인한다.
4. cache identity/exposure를 결정한다: sparse와 sequential fingerprint가 조용히 섞이지 않게
   하고, candidate 모드를 진단용으로 남길지 production 모드로 만들지 결정하며, fingerprint가
   달라질 경우 engine/cache version 영향을 기록한다.
5. HEVC/AV1 gate는 현재 생성 클립 증명을 넘어 codec별 실제 라이브러리 exactness 증명과
   executor landing/EOF/cancel 검증이 있어야 해제할 수 있다.
6. 그 증거로 새 Gate/정책 검토를 수행한다. 그때까지 기본값은 `RefuseAll`/sequential이다.

## 5. 검증 / 기록

- 5회 cold 결과: default 외부 median 348,793.966 ms (min 346,001.110, max 367,750.659, range 21,749.549, mean 352,177.492) vs sparse-candidate median 96,222.982 ms (min 95,274.712, max 97,047.916, range 1,773.204, mean 96,198.130); median 비율 3.6249× (절감 252,570.984 ms, 72.41%); decoded frames 1,365,605 vs 111,974 (12.1957× 적음); sampled/kept 6,149/1,621 동일; 10회 모두 exit 0.
- parity 비교: 10회 모두 `scanned=219 added=219 analyzed=219 failed=0 candidates=169 groups=132 indexedVideos=219 videoCandidatePairs=169`; 219개 DB `files` 행(15컬럼) digest가 모든 실행에서 `579e5263179e42aa290de4625ebc133ecbadbb057283ff0d1fc7d0e2350c37bc`로 동일하며 `.187` sparse 참조 DB `g2_187_hist_run`(219행)과도 일치. default 1회 `videoHwFiles=42`(52 대신, probe 변동)지만 필드·카운터 차이 0.
- `.193` 기준 검증: CPU CTest 146/146, GPU CTest 147/147, CPU/GPU `/W4` 프로젝트 경고 0,
  4 binaries `0.9.4.193`, `scripts/check_docs.ps1` OK.
- 이 검토로 제품 소스 변경 없음; engine 1.5.2 / DB 1.0.6 / schema 9 / cache 11 / protocol 1 불변.

## 6. 참고

- `docs/build-history/0.9.4.183.ko.md` — exact sparse/sample-only 후보 검증(opt-in)
- `docs/build-history/0.9.4.187.ko.md` — G2 4K H.264/HEVC/AV1 parity/fallback 증명
- `docs/build-history/0.9.4.193.ko.md` — MSVC `/W4` 기준 빌드/테스트
- `docs/worklog/0.9.4-part4.ko.md` — 세션 기록
- `docs/development-roadmap.ko.md` — Node E 종결/갱신
- `docs/architecture/video-similarity-search.ko.md` — sparse-seek 정책 참조
