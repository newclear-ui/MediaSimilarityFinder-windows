# 현재 상태 (Current State)

> 새 세션이 **가장 먼저** 읽는 1페이지 요약이다. 80줄 이내를 유지한다.
> 이 문서는 요약/인덱스이며, 판정과 수치의 **원본은 아래 링크된 문서**다.

- 갱신: 2026-12-21
- 버전: **0.9.4.185**
- engine **1.5.2** / cache format **11** (출처: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (출처: `src/database.h`, `docs/llms.txt`)
- CPU CTest **145/145**, GPU CTest **146/146**
- CI(GitHub Actions) CPU/CUDA **green** — 전체 스위트 실행, 환경 미충족 1건은 `Skipped` (근거: `docs/build-history/0.9.4.174.ko.md` §7)

## 지금 하는 일

- 프로세스 분리 **P1-P4 완료**, G4/G6 검증 완료(.111)
- **0.9.4.185**: 타입별 적응형 영상 디코드(codec/해상도 버킷 + 실제 사용 기록) — walk 후 메타데이터 사전 분류로 대기 동영상을 타입별로 나누고, 정책 없는 각 버킷은 적격 대표 파일(길이 ≥8초, short side ≥360px) 하나를 워커 시작 전에 최대 4초·3회 교대 HW/SW 중앙값으로 격리 측정(96/32 정확 패리티, HW ≥5% 빠름; HW가 한 번도 안 쓰이면 명시적 SW). additive `[videoDecodeBuckets]`에 저장·재사용(재probe 없음), CPU/GPU/드라이버 identity 불일치 시 재학습; 완료 스캔은 타입별 파일 수/HW 파일 수/HW·SW 디코드 ms 기록; tiny/short 파일은 정책을 결정하지 않음; 명시적 `MSF_VIDEO_HW`/GPU off 동작 유지. 과거 219 cold 패리티 완전 동일(전 필드·매치 132쌍·TP 132/FP 0·점수 차이 0; 6버킷: H.264 52파일 HW, MPEG-4 167파일 SW); cold wall 369.073 s vs `.184` 342.099 s(+7.885%, 1회성 사전분류/probe 약 8.4초 포함, 단일 실행·속도 향상 주장 없음). 1,000 cold `.182` 대비 패리티 동일(999 지문·필드 차이 0, 후보 135/그룹 0/동일 f0332 실패; 3 H.264 버킷 모두 HW), wall 981.356 s(`.182` 대비 +5.329%, 1회성 사전분류/probe 약 20.6초 포함, 단일 실행·속도 향상 주장 없음). engine/DB/schema/cache/판정 불변
- **0.9.4.184**: D3D11VA/SW 적응형 영상 디코드(AUTO + 프로파일 INI) — additive `[videoDecode]` 프로파일 결과와 첫 uncached 동영상 대상 스캔 단위 HW/SW probe(최대 8초, 패리티 필수, HW ≥5% 빠름), profile 재사용 시 재probe 생략, `gpuEnabled=false` SW 강제, 명시적 `MSF_VIDEO_HW` override 유지. 과거 219 cold 343.644→342.099 s(−0.45%, 단일 실행 변동; 전 필드·매치 132쌍·점수 동일, probe HW 3.06× 빠름); 1,000 샘플 cold 931.702→917.062 s(−1.57%, 단일 실행 변동; 999 지문/후보 135/그룹 0/동일 `f0332.mp4` 실패, probe HW 1.60× 빠름). 기본 D3D11VA/LegacyV3, engine/DB/schema/cache/판정 불변. 내장/저성능 GPU 실기 검증 대기
- **0.9.4.183**: exact sparse/sample-only 후보 검증(opt-in `MSF_VIDEO_SAMPLING=sparse-candidate`) — 실행기 timestamp·EOF flush/drain·endpoint tolerance·landing 이전 keyframe 재시도 보완. 1,000 샘플 931.702→410.044 s(2.272×, 지문/후보 135/그룹 0/실패 동일), 과거 219 샘플 343.644→86.241 s(3.985×, decoded 12.20× 감소, 매치 132쌍·점수 완전 동일). 기본은 RefuseAll/sequential 유지, `.182` 영구 아카이브 추가(174·181·182)
- **0.9.4.181**: dataset fingerprint 8-worker 병렬 해싱 — `computeDatasetFingerprint` cache miss 파일 SHA-256을 최대 `min(8, hardware_concurrency)` worker로 분할(정렬 manifest·cache callback·progress는 호출 스레드 유지, `MSF_DATASET_FP_THREADS` 진단). 1,000 샘플 cold 962.060→930.785 s(3.251% 단축, dataset fingerprint 27.731→5.010 s=5.535×), 과거 219 샘플 cold 481.530→413.332 s(14.163% 단축), 지문/판정 완전 동일(과거 매치 132쌍·TP 132/FP 0·recall 36.97%). NVDEC opt-in 교차: 1,000 무이득(+0.27%), 과거 1.975× 느림·매치 132→127로 기본 채택 부적격(기본 D3D11VA 유지). 엔진/DB/schema/cache/판정 불변
- **0.9.4.179**: P3 NVDEC/Vulkan Video — FFmpeg에 `nvcodec`·`vulkan` 추가, `MSF_VIDEO_HW=nvdec|vulkan` opt-in(기본 D3D11VA 유지). 필드 50 검색 빌드+1225쌍 비교 총시간 SW 447.322 s→NVDEC 170.564 s(2.623×, 최고), D3D11VA 181.517 s(2.464×), D3D12VA 176.874 s(2.529×), Vulkan 199.272 s(2.245×). HW 50/50, 지문은 f07 1파일 2비트 외 동일, 1225쌍 점수 합 43.0569 동일. QSV/AMF는 하드웨어 부재로 미검증. 엔진/DB/schema/cache/판정 불변
- **CI 재현성 확보**: vcpkg baseline 고정·dav1d patch·캐시, 환경 의존 테스트 4건을 제외하지 않고 자체 판정(SKIP exit 77)

## 이어갈 작업 (다음 3개)

1. 실제 Windows acceptance 항목 실행·기록 (LocalDumps+PDB, 전체 사용자 데이터셋 재스캔, Test Mode 토글/스크래치 격리, 미리보기/선택, Tiles/ListMode, 대형 데이터셋 순회) — 절차: `docs/architecture/product-acceptance-runbook.ko.md`
2. **(G2)** Exact sparse 4K H.264/HEVC/AV1 정확도·fallback 증명 후 Gate 검토; 성능 변경 acceptance에는 5회 cold 통계 사용
3. 최종 Search/Index/Comparison acceptance 재확인

## 블로커

- **실제 Windows acceptance** 미완
- **적응형 디코드 AUTO**: `.185` 타입별 버킷을 RTX 3080 Ti에서 구현·검증; 추가 GPU가 없어 실제 내장/저성능 GPU 실기 검증 **DEFERRED (2026-12-21 사용자)** — 코드 개선은 계속 가능
- **Sparse production**: 기본은 `ExactnessPolicy::RefuseAll`로 차단; 0.9.4.183 opt-in 검증은 패리티 PASS했으나 4K H.264/HEVC/AV1 증명 전까지 기본 채택 보류
- **F-1 CONDITIONAL**: NVDEC production adoption **NO**
- GPU MAX share boost: 문서화된 gap

## 노드/판정 요약

| 영역 | 상태 |
|---|---|
| A / B / C / D / I | CLOSED / COMPLETE |
| E | CLOSED / NOT ACCEPTED (sparse exactness 미입증, RefuseAll) |
| F-1 | CONDITIONAL (NVDEC production NO) |
| S0–S3 | CLOSED |
| S4 | CLOSED (기능 acceptance .112 + 제품 acceptance) |
| S5 | NOT CLOSED (XMP-REAL-001 부분 측정) |
| S6 | NOT STARTED / DEFERRED (실측 미실행) |
| S7 / S8 | NOT STARTED |

## 불변 조건 (건드리면 안 되는 것)

- engine **1.5.2** / cache format **11** — 변경 시 build-history 에 근거를 남긴다
- **V1/V2 동결**, V3는 실험 opt-in이며 기본값이 아니다
- 기존 판정(CLOSED / CONDITIONAL / DEFERRED / NOT ACCEPTED)을 임의로 승격하지 않는다

## 재시도 금지 (측정으로 기각)

D9b · 캐시 용량 32 · scoring-path duplication · `WICBitmapInterpolationModeFant` · EXIF skip · cache mutex contention · Factory2 fallback · raw OS file-open.
근거: `docs/worklog/0.9.4.ko.md` 실험 인덱스.

## 새 세션 읽는 순서

1. **이 문서** (필수)
2. `docs/development-progress.ko.md` 의 **Active Build Queue 절만** (필수)
3. 활성 Node brief — 작업 착수 시
4. matrix / roadmap — 노드 단위 상세가 필요할 때만
5. build-history / architecture / worklog / version-index — 해당 작업 시

## 작업별 필수 참조

- acceptance 실행: `docs/architecture/product-acceptance-runbook.ko.md`
- crash 대응: `docs/architecture/crash-response-runbook.ko.md`
- 문서 작성·이동: `docs/document-naming.ko.md`
- 소스 구조 변경: `docs/STRUCTURE.md`
- 실험 기록·기각 후보: `docs/worklog/0.9.4.ko.md` 실험 인덱스

## 시작 시 읽지 않는 문서 (온디맨드)

- `docs/version-index.md` (77 KB), `docs/worklog/0.9.4.ko.md` (50 KB), `docs/development-progress-detail.ko.md` (167 KB), `docs/build-history/README.ko.md` (117 KB)
- 위 문서는 조회·인용이 필요할 때만 연다. 시작 시 통째로 읽지 않는다.
