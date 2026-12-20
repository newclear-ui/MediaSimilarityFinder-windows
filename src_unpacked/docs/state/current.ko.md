# 현재 상태 (Current State)

> 새 세션이 **가장 먼저** 읽는 1페이지 요약이다. 80줄 이내를 유지한다.
> 이 문서는 요약/인덱스이며, 판정과 수치의 **원본은 아래 링크된 문서**다.

- 갱신: 2026-12-21
- 버전: **0.9.4.183**
- engine **1.5.2** / cache format **11** (출처: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (출처: `src/database.h`, `docs/llms.txt`)
- CPU CTest **145/145**, GPU CTest **146/146**
- CI(GitHub Actions) CPU/CUDA **green** — 전체 스위트 실행, 환경 미충족 1건은 `Skipped` (근거: `docs/build-history/0.9.4.174.ko.md` §7)

## 지금 하는 일

- 프로세스 분리 **P1-P4 완료**, G4/G6 검증 완료(.111)
- **0.9.4.183**: exact sparse/sample-only 후보 검증(opt-in `MSF_VIDEO_SAMPLING=sparse-candidate`) — 실행기 timestamp·EOF flush/drain·endpoint tolerance·landing 이전 keyframe 재시도 보완. 1,000 샘플 931.702→410.044 s(2.272×, 지문/후보 135/그룹 0/실패 동일), 과거 219 샘플 343.644→86.241 s(3.985×, decoded 12.20× 감소, 매치 132쌍·점수 완전 동일). 기본은 RefuseAll/sequential 유지, `.182` 영구 아카이브 추가(174·181·182)
- **0.9.4.182**: 크기 기준 LPT 동영상 디스패치 — walk 중 동영상 변경분을 skeleton 체크포인트와 함께 모아 두고, walk 입력 완료 후 `size` 내림차순·`path` 오름차순으로 정렬해 기존 rolling worker window에 투입. 1,000 샘플 cold 931.702 s(`.181` 930.785 대비 +0.10% 중립), 과거 219 샘플 cold 413.332→343.644 s(**16.86% 단축**, 1.2028×), 평균 동시 build 6.956→8.372/9, 지문·매치 132쌍·점수 완전 동일. 엔진/DB/schema/cache/판정 불변. 장기 아카이브는 174·181 유지(175~180 휴지통), 182 추가
- **0.9.4.181**: dataset fingerprint 8-worker 병렬 해싱 — `computeDatasetFingerprint` cache miss 파일 SHA-256을 최대 `min(8, hardware_concurrency)` worker로 분할(정렬 manifest·cache callback·progress는 호출 스레드 유지, `MSF_DATASET_FP_THREADS` 진단). 1,000 샘플 cold 962.060→930.785 s(3.251% 단축, dataset fingerprint 27.731→5.010 s=5.535×), 과거 219 샘플 cold 481.530→413.332 s(14.163% 단축), 지문/판정 완전 동일(과거 매치 132쌍·TP 132/FP 0·recall 36.97%). NVDEC opt-in 교차: 1,000 무이득(+0.27%), 과거 1.975× 느림·매치 132→127로 기본 채택 부적격(기본 D3D11VA 유지). 엔진/DB/schema/cache/판정 불변
- **0.9.4.180**: P2 비동기 동영상 디스패치 + 스캔 단계 프로파일링 — 고정 wave 대기를 rolling worker window로 교체, `VideoBuildStats`/JSON `videos.*`에 open/derive32/fingerprint/select/phashWall/crop/cacheLoad/cacheSave/persist 추가, 헤드리스 `--scan`이 `stages ...` 출력. 1,000 mp4 샘플 cold 1,017.569→962.060 s(5.455% 단축, 1.0577×; `.175` 대비 28.571% 단축). 지문/후보 135/그룹 0/실패 1개 동일, worker 점유 95.04%, decode sweep이 build의 99.85%(decode core 97.54%). `MSF_VIDEO_THREADS` 진단은 차이 없음(단일 실행). 엔진/DB/schema/cache/기본값 불변
- **0.9.4.179**: P3 NVDEC/Vulkan Video — FFmpeg에 `nvcodec`·`vulkan` 추가, `MSF_VIDEO_HW=nvdec|vulkan` opt-in(기본 D3D11VA 유지). 필드 50 검색 빌드+1225쌍 비교 총시간 SW 447.322 s→NVDEC 170.564 s(2.623×, 최고), D3D11VA 181.517 s(2.464×), D3D12VA 176.874 s(2.529×), Vulkan 199.272 s(2.245×). HW 50/50, 지문은 f07 1파일 2비트 외 동일, 1225쌍 점수 합 43.0569 동일. QSV/AMF는 하드웨어 부재로 미검증. 엔진/DB/schema/cache/판정 불변
- **0.9.4.178**: P2 행 병합 GPU SSIM 배치 — `video_similarity`가 32행 블록의 후보를 모아 최대 4096쌍 공유 `ssimBatchPair` 배치로 처리, 결과 역매핑·DP/통계/CPU fallback 계약 유지. `video_sim_perf_test` 400회 중앙값 329.71→103.27 ms(3.193×), DTW GPU 4.9277→2.0456 ms(2.409×), 40×140 경계 시험 통과. pinned staging은 대용량 이득 없음으로 보류. 기본값·엔진/DB/schema/cache 불변
- **CI 재현성 확보**: vcpkg baseline 고정·dav1d patch·캐시, 환경 의존 테스트 4건을 제외하지 않고 자체 판정(SKIP exit 77)

## 이어갈 작업 (다음 3개)

1. 실제 Windows acceptance 항목 실행·기록 (LocalDumps+PDB, 전체 사용자 데이터셋 재스캔, Test Mode 토글/스크래치 격리, 미리보기/선택, Tiles/ListMode, 대형 데이터셋 순회) — 절차: `docs/architecture/product-acceptance-runbook.ko.md`
2. 최종 Search/Index/Comparison acceptance 재확인
3. GPU MAX share boost gap 정리(문서 기준)

## 블로커

- **실제 Windows acceptance** 미완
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
