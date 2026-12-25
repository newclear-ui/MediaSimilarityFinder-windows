# 현재 상태 (Current State)

> 새 세션이 **가장 먼저** 읽는 1페이지 요약이다. 80줄 이내를 유지한다.
> 이 문서는 요약/인덱스이며, 판정과 수치의 **원본은 아래 링크된 문서**다.

- 갱신: 2026-12-25
- 버전: **0.9.4.188**
- engine **1.5.2** / cache format **11** (출처: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (출처: `src/database.h`, `docs/llms.txt`)
- CPU CTest **146/146**, GPU CTest **147/147**
- CI(GitHub Actions): CPU/CUDA 워크플로는 `workflow_dispatch` 전용, 마지막 실행은 0.9.4.174(각 145개, green). 현재 0.9.4.188은 로컬 CPU/GPU CTest로 검증(근거: `BUILD_STATUS.md`, `docs/build-history/0.9.4.174.ko.md` §7)

## 지금 하는 일

- **0.9.4.187**: G2 exact sparse 4K H.264/HEVC/AV1 패리티·fallback 증명 — 생성 4K 클립(30fps 4s: H.264 8bit keyint30 B3 ref4, HEVC 10bit open-GOP, AV1 10bit SVT-AV1)에서 실행기 exact sparse가 sequential과 96×96/32×32 픽셀·timestamp 100% 동일(HW-first/SW 12/12, 5 targets, landing/seek 오류 0); 지문 엔진·실제 `MediaSearchEngine::scan`에서 H.264 sparse-candidate 지문 동일(accepted, seeks 5), HEVC/AV1은 보수적 codec 게이트로 명시적 fallback(`HEVCFallback`/`SparseUnsupported`)·지문 동일, 기본 `off`/adaptive는 sequential 동일; benchmark JSON sampling telemetry에 사유 카운트 노출. `video_sparse_4k_test` CTest 추가(149 checks, 인코더 없으면 SKIP 77); planner selfcheck 36 checks; 기존 219(219 분석/실패 0, 169 후보/132 그룹, 지문 필드 차이 0) 및 1,000 세트 지문 필드 완전 동일. 기본 `ExactnessPolicy::RefuseAll`/sequential과 HEVC/AV1 차단은 Gate 검토 전까지 유지(자동 승격 없음); engine/DB/schema/cache/판정/성능 불변
- **0.9.4.188**: 검증·규칙 정합성 정리 — `video_sparse_4k_test`가 PATH의 모든 FFmpeg 후보에서 `-encoders`를 확인해 libx264/libx265/AV1 인코더가 있는 FFmpeg를 선택(정규 빌드의 vcpkg 축약 FFmpeg는 건너뛰고 G2 149 checks 실제 실행). CPU/CUDA CI에 인코더 지원 FFmpeg 준비 단계, CUDA 워크플로를 `build_windows_gpu.ps1`/`build-windows-gpu`·버전 기반 아티팩트로 현행화. `package_portable.ps1`을 `build-windows-gpu` 기본·`D:\Temp\OpenCodeWork` 스테이징(`src_unpacked` 밖)·직접 삭제 제거·`safe_remove.ps1` 5개 회전으로 재작성, `backup_src.ps1` 회전도 `safe_remove.ps1` 사용. `check_docs.ps1`에 vcpkg 버전·문서 cache 버전 검사 추가, `AGENTS.md` 백업 5개 통일, 문서 드리프트 별도 `docs:` 커밋(`ea2df4f`) 정리. engine/DB/schema/cache/판정 불변. CPU 146/146(wall 336.158 s)·GPU 147/147(wall 353.145 s), G2 테스트 정규 PATH 149 checks PASS, 4 binaries 0.9.4.188
- 프로세스 분리 **P1-P4 완료**, G4/G6 검증 완료(.111)
- **0.9.4.185**: 타입별 적응형 영상 디코드(codec/해상도 버킷 + 실제 사용 기록) — walk 후 메타데이터 사전 분류로 대기 동영상을 타입별로 나누고, 정책 없는 각 버킷은 적격 대표 파일(길이 ≥8초, short side ≥360px) 하나를 워커 시작 전에 최대 4초·3회 교대 HW/SW 중앙값으로 격리 측정(96/32 정확 패리티, HW ≥5% 빠름; HW가 한 번도 안 쓰이면 명시적 SW). additive `[videoDecodeBuckets]`에 저장·재사용(재probe 없음), CPU/GPU/드라이버 identity 불일치 시 재학습; 완료 스캔은 타입별 파일 수/HW 파일 수/HW·SW 디코드 ms 기록; tiny/short 파일은 정책을 결정하지 않음; 명시적 `MSF_VIDEO_HW`/GPU off 동작 유지. 과거 219 cold 패리티 완전 동일(전 필드·매치 132쌍·TP 132/FP 0·점수 차이 0; 6버킷: H.264 52파일 HW, MPEG-4 167파일 SW); cold wall 369.073 s vs `.184` 342.099 s(+7.885%, 1회성 사전분류/probe 약 8.4초 포함, 단일 실행·속도 향상 주장 없음). 1,000 cold `.182` 대비 패리티 동일(999 지문·필드 차이 0, 후보 135/그룹 0/동일 f0332 실패; 3 H.264 버킷 모두 HW), wall 981.356 s(`.182` 대비 +5.329%, 1회성 사전분류/probe 약 20.6초 포함, 단일 실행·속도 향상 주장 없음). engine/DB/schema/cache/판정 불변
- **0.9.4.184**: D3D11VA/SW 적응형 영상 디코드(AUTO + 프로파일 INI) — additive `[videoDecode]` 프로파일 결과와 첫 uncached 동영상 대상 스캔 단위 HW/SW probe(최대 8초, 패리티 필수, HW ≥5% 빠름), profile 재사용 시 재probe 생략, `gpuEnabled=false` SW 강제, 명시적 `MSF_VIDEO_HW` override 유지. 과거 219 cold 343.644→342.099 s(−0.45%, 단일 실행 변동; 전 필드·매치 132쌍·점수 동일, probe HW 3.06× 빠름); 1,000 샘플 cold 931.702→917.062 s(−1.57%, 단일 실행 변동; 999 지문/후보 135/그룹 0/동일 `f0332.mp4` 실패, probe HW 1.60× 빠름). 기본 D3D11VA/LegacyV3, engine/DB/schema/cache/판정 불변. 내장/저성능 GPU 실기 검증 대기
- **0.9.4.183**: exact sparse/sample-only 후보 검증(opt-in `MSF_VIDEO_SAMPLING=sparse-candidate`) — 실행기 timestamp·EOF flush/drain·endpoint tolerance·landing 이전 keyframe 재시도 보완. 1,000 샘플 931.702→410.044 s(2.272×, 지문/후보 135/그룹 0/실패 동일), 과거 219 샘플 343.644→86.241 s(3.985×, decoded 12.20× 감소, 매치 132쌍·점수 완전 동일). 기본은 RefuseAll/sequential 유지, `.182` 영구 아카이브 추가(174·181·182)
- **CI 재현성 확보**: vcpkg baseline 고정·dav1d patch·캐시, 환경 의존 테스트 5건을 제외하지 않고 자체 판정(SKIP exit 77); 워크플로는 수동 `workflow_dispatch`

## 이어갈 작업 (다음 3개)

1. 실제 Windows acceptance 항목 실행·기록 (LocalDumps+PDB, 전체 사용자 데이터셋 재스캔, Test Mode 토글/스크래치 격리, 미리보기/선택, Tiles/ListMode, 대형 데이터셋 순회) — 절차: `docs/architecture/product-acceptance-runbook.ko.md`
2. **(G2 후속)** exact sparse 4K H.264/HEVC/AV1 패리티·fallback 증명에 대한 별도 Gate/정책 검토 요청 — 기본 `ExactnessPolicy::RefuseAll`/sequential 유지, 성능 변경 acceptance에는 5회 cold 통계 사용
3. 최종 Search/Index/Comparison acceptance 재확인

## 블로커

- **실제 Windows acceptance** 미완
- **적응형 디코드 AUTO**: `.185` 타입별 버킷을 RTX 3080 Ti에서 구현·검증; 추가 GPU가 없어 실제 내장/저성능 GPU 실기 검증 **DEFERRED (2026-12-21 사용자)** — 코드 개선은 계속 가능
- **Sparse production**: 기본은 `ExactnessPolicy::RefuseAll`/sequential 유지; 0.9.4.187 G2 4K H.264/HEVC/AV1 패리티·fallback 증명 완료(실행기 100% 패리티, HEVC/AV1 명시적 fallback, 219/1,000 필드 동일)했으나 별도 Gate/정책 검토 전까지 기본 채택 보류
- **F-1 CONDITIONAL**: NVDEC production adoption **NO**
- GPU MAX share boost: 문서화된 gap

## 노드/판정 요약

| 영역 | 상태 |
|---|---|
| A / B / C / D / I | CLOSED / COMPLETE |
| E | CLOSED / NOT ACCEPTED(종결 당시 sparse exactness 미입증, RefuseAll 유지; .187 G2 증명 완료, 별도 Gate/정책 검토 대기) |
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
