# 현재 상태 (Current State)

> 새 세션이 **가장 먼저** 읽는 1페이지 요약이다. 80줄 이내를 유지한다.
> 이 문서는 요약/인덱스이며, 판정과 수치의 **원본은 아래 링크된 문서**다.

- 갱신: 2026-12-29
- 버전: **0.9.4.202**
- engine **1.5.2** / cache format **11** (출처: `BUILD_STATUS.md`)
- DB **1.0.6** / benchmark schema **9** (출처: `src/database.h`, `docs/llms.txt`)
- CPU CTest **146/146**, GPU CTest **147/147**
- CI(GitHub Actions): CPU/CUDA 워크플로는 `workflow_dispatch` 전용, 마지막 실행은 0.9.4.174(각 145개, green). 현재 0.9.4.198는 로컬 CPU/GPU CTest로 검증(근거: `BUILD_STATUS.md`, `docs/build-history/0.9.4.174.ko.md` §7)

## 지금 하는 일

- **0.9.4.202**: 앱/백엔드 아이콘 통일 — `resources/backend.ico`와 `resources/backend-icon-256.png`를 `app.ico`/`app-icon-256.png`와 바이트 단위로 동일하게 변경(`backend.ico`/PNG SHA-256 동일); 기존 `IDI_APPICON`/`IDI_BACKENDICON` RC 연결 유지로 GUI/Backend Release 실행 파일이 탐색기·작업 관리자에서 같은 아이콘을 포함하고 창/작업 표시줄(`:/icons/app.ico`)·트레이 아이콘과 일치; `ui_usability_test`에 ICO/PNG 쌍 바이트 동등성 검사 추가(87 → 89 checks); `portable-release/` `.202` 스테이지로 갱신(Index/설정 보존). 새 아트 없음(`.201` 콘셉트 검토 유지); engine/DB/schema/cache/판정/기본 strict 정책 불변; 속도 향상 주장 없음. 상세 `docs/build-history/0.9.4.202.ko.md`
- **0.9.4.201**: 깨진 이미지·동영상 복구 옵션과 추천 창 — Settings > General `ui/recoverBroken`(기본 ON) 체크박스(`recoverBrokenBox`), 실패 파일 발견 시 비차단 추천 창(`recoveryDialog`: 목록, Skip/Recover) 표시; `SearchReport`가 실패 이미지/동영상 경로를 제공하고 `brokenFilesFound`(worker/session/IPC `BROKEN_FILES`)로 GUI에 전달; 복구 스캔은 정착된 `analysis_failed` 행을 재시도하며 동영상은 인스턴스별 강제 부분 지문(환경변수 변경 없음), 이미지는 WIC/PGM 실패 후 허용적 FFmpeg 첫 프레임 fallback; `recoveryDone` 결과 표시, 자기 재추천 없음, 원본 파일 미수정. 트레이 아이콘을 `app.ico`로 교체하고 로컬 `portable-release/`를 `.201` 포터블 스테이지로 갱신; 아이콘 콘셉트 검토는 인디고 둥근 사각형 후보를 유지하되 추후 동영상/필름 스트립 단서+중복/비교 모티프를 제안. `ui_usability_test` 73 → 87 checks; CPU 146/146, GPU 147/147; engine/DB/schema/cache/판정/기본 strict 정책 불변; 속도 향상 주장 없음. 상세 `docs/build-history/0.9.4.201.ko.md`
- **0.9.4.200**: Modern UI 2차 — QPainter 플랫 벡터 아이콘 세트(`gui/icons.h`: Play/Pause/Stop/Eye/FolderOpen/ShieldCheck/FileText/Flask/Sliders/HelpCircle/Grid/List)로 Modern의 이모지/문자 기호 컨트롤 대체(Classic은 아이콘 제거 후 기존 문자/이모지 라벨 복원); 새 앱/백엔드 아이콘(`app.ico`/`app-icon-256.png`, `backend.ico`/`backend-icon-256.png`)과 12px `check.png`/`chevron-down.png` 갱신; 툴바 재그룹화(Start/Pause/Stop | Detailed Logs/Search Log | resource/settings)와 명시적 4–8px gap·구분선으로 Start가 상세 로그와 붙지 않게 함; `:focus`는 테두리만 변경, Monitor ON은 hover/pressed/focus에서도 단색 초록 유지, Test Mode ON은 단색 indigo 유지, Search Log 준비 상태는 채워진 보라 알약이 아닌 테두리형 액션; 상태바 이모지 Modern 제거. `.199` Phase 1 접근성 개선(토큰, tonal 비활성 선택 >=4.5:1, 접근성 이름, 표 형식 숫자)과 Classic 불변/양쪽 선택 가능 유지. `ui_usability_test` 51 → 73 checks; CPU 146/146, GPU 147/147; engine/DB/schema/cache/판정 불변. 상세 `docs/build-history/0.9.4.200.ko.md`
- **0.9.4.188**: 검증·규칙 정합성 정리 — `video_sparse_4k_test`가 PATH의 모든 FFmpeg 후보에서 `-encoders`를 확인해 libx264/libx265/AV1 인코더가 있는 FFmpeg를 선택(정규 빌드의 vcpkg 축약 FFmpeg는 건너뛰고 G2 149 checks 실제 실행). CPU/CUDA CI에 인코더 지원 FFmpeg 준비 단계, CUDA 워크플로를 `build_windows_gpu.ps1`/`build-windows-gpu`·버전 기반 아티팩트로 현행화. `package_portable.ps1`을 `build-windows-gpu` 기본·`D:\Temp\OpenCodeWork` 스테이징(`src_unpacked` 밖)·직접 삭제 제거·`safe_remove.ps1` 5개 회전으로 재작성, `backup_src.ps1` 회전도 `safe_remove.ps1` 사용. `check_docs.ps1`에 vcpkg 버전·문서 cache 버전 검사 추가, `AGENTS.md` 백업 5개 통일, 문서 드리프트 별도 `docs:` 커밋(`ea2df4f`) 정리. engine/DB/schema/cache/판정 불변. CPU 146/146(wall 336.158 s)·GPU 147/147(wall 353.145 s), G2 테스트 정규 PATH 149 checks PASS, 4 binaries 0.9.4.188
- 프로세스 분리 **P1-P4 완료**, G4/G6 검증 완료(.111)
- **0.9.4.185**: 타입별 적응형 영상 디코드(codec/해상도 버킷 + 실제 사용 기록) — walk 후 메타데이터 사전 분류로 대기 동영상을 타입별로 나누고, 정책 없는 각 버킷은 적격 대표 파일(길이 ≥8초, short side ≥360px) 하나를 워커 시작 전에 최대 4초·3회 교대 HW/SW 중앙값으로 격리 측정(96/32 정확 패리티, HW ≥5% 빠름; HW가 한 번도 안 쓰이면 명시적 SW). additive `[videoDecodeBuckets]`에 저장·재사용(재probe 없음), CPU/GPU/드라이버 identity 불일치 시 재학습; 완료 스캔은 타입별 파일 수/HW 파일 수/HW·SW 디코드 ms 기록; tiny/short 파일은 정책을 결정하지 않음; 명시적 `MSF_VIDEO_HW`/GPU off 동작 유지. 과거 219 cold 패리티 완전 동일(전 필드·매치 132쌍·TP 132/FP 0·점수 차이 0; 6버킷: H.264 52파일 HW, MPEG-4 167파일 SW); cold wall 369.073 s vs `.184` 342.099 s(+7.885%, 1회성 사전분류/probe 약 8.4초 포함, 단일 실행·속도 향상 주장 없음). 1,000 cold `.182` 대비 패리티 동일(999 지문·필드 차이 0, 후보 135/그룹 0/동일 f0332 실패; 3 H.264 버킷 모두 HW), wall 981.356 s(`.182` 대비 +5.329%, 1회성 사전분류/probe 약 20.6초 포함, 단일 실행·속도 향상 주장 없음). engine/DB/schema/cache/판정 불변
- **0.9.4.184**: D3D11VA/SW 적응형 영상 디코드(AUTO + 프로파일 INI) — additive `[videoDecode]` 프로파일 결과와 첫 uncached 동영상 대상 스캔 단위 HW/SW probe(최대 8초, 패리티 필수, HW ≥5% 빠름), profile 재사용 시 재probe 생략, `gpuEnabled=false` SW 강제, 명시적 `MSF_VIDEO_HW` override 유지. 과거 219 cold 343.644→342.099 s(−0.45%, 단일 실행 변동; 전 필드·매치 132쌍·점수 동일, probe HW 3.06× 빠름); 1,000 샘플 cold 931.702→917.062 s(−1.57%, 단일 실행 변동; 999 지문/후보 135/그룹 0/동일 `f0332.mp4` 실패, probe HW 1.60× 빠름). 기본 D3D11VA/LegacyV3, engine/DB/schema/cache/판정 불변. 내장/저성능 GPU 실기 검증 대기
- **CI 재현성 확보**: vcpkg baseline 고정·dav1d patch·캐시, 환경 의존 테스트 5건을 제외하지 않고 자체 판정(SKIP exit 77); 워크플로는 수동 `workflow_dispatch`

## 이어갈 작업 (다음 3개)

1. 실제 Windows acceptance 마무리 — 자동+데이터 PASS: PDB 짝, LocalDumps, Test Mode 토글/스크래치 격리, 미리보기/선택, Tiles/ListMode; images-only 재스캔 PASS; **전체 사용자 데이터셋 baseline 재스캔 PASS**(exit 0, 98,963,379 ms = 27시간 29분; 스캔 280,120 / 분석 98,225 / 실패 284; 신규 동영상 94,234개; 재사용 baseline `D:\Temp\OpenCodeWork\msf_user_index_full_193\app\Index\825f6e53bf5cd543397e7b6c45258edd` + `baseline_manifest.sha256`); **`.ts`→`.mp4` 이름변경(334개; 1건 충돌 `video_ts.mp4`) + video 범위 증분 재스캔 PASS**(exit 0, 1,838,858.922 ms = 30분 39초; 스캔 97,577 / 분석 336 / 실패 6; 추가 신규 동영상 8개도 색인; baseline 갱신·체크섬); **`.194` 실패 동영상 재시도로 189/291 복구**(102개 잔여: 절단/timestamp 불일치 100 + 판독 불가 2; baseline 280,462행/동영상 지문 97,475/실패 102/매치 15,294); **`.195` 실패 재시도로 79/102 복구**(23개 잔여: duration 불일치 4 + 절단/부분 17 + 초기화 없는 조각 2; baseline 280,462행/동영상 지문 97,554/실패 23/매치 15,294); **`.196` 강제 복구로 21/23 복구**(원점 재시도 3 + 강제 부분 18; 초기화 없는 조각 2 잔여 → 이후 휴지통 이동; cleanup videos 재스캔 exit 0, 1,303,777.885 ms, removed=2, analyzed=0, failed=0; 최종 baseline 280,460행/동영상 지문 97,575/실패 0/매치 15,294); **2026-12-27 `.197` acceptance 재점검: GUI 테스트 7/7 PASS, PDB 짝 4/4, LocalDumps PASS, 실제 GUI가 기준선 복사본 로드 280,460행 / 9,169그룹 / 중복 파일 20,677 / 저장 매칭 15,294건(근거 `D:\Temp\OpenCodeWork\accept_197`); 수동 육안 확인은 여전히 대기; **`.198` 리스트 → 큰/아주 큰 아이콘 그룹 그리드 겹침 수정(`IconGridDelegate`; `view_mode_probe` 326 checks)** (`docs/build-history/0.9.4.193.ko.md` §7, `docs/build-history/0.9.4.194.ko.md` §4, `docs/build-history/0.9.4.195.ko.md` §4, `docs/build-history/0.9.4.196.ko.md` §4, `docs/build-history/0.9.4.197.ko.md` §4, `docs/build-history/0.9.4.198.ko.md` §4); **2026-12-28 acceptance 재확인: CTest 부분집합 30/30, 기준선 DB/UI 교차 확인(280,460파일 / 15,294매치 / 9,169그룹 / 20,677파일 / 실패 0 / 강제 메타 경로 18), 실제 `.198` GUI 로드/미리보기/Test Mode/Tiles/List/Large/XL 겹침 0 PASS(근거 `D:\Temp\OpenCodeWork\accept_198\acceptance_198_summary.txt`); 사용자 수동 육안 확인은 남음(`docs/build-history/0.9.4.198.ko.md` §6)**
2. **(G2 Gate 검토 완료 — 승격 없음)** HEVC/AV1 gate와 기본 `ExactnessPolicy::RefuseAll`/sequential 유지, H.264 후보 검증은 opt-in 유지; 5회 cold 통계 기록(`docs/build-history/G2-exact-sparse-gate-review.ko.md`)
3. 최종 Search/Index/Comparison acceptance 재확인 마무리 — 2026-12-28 증거 수집 완료(`docs/build-history/0.9.4.198.ko.md` §6); 사용자 수동 육안 확인만 남음; S5 전체 280k-tree 5-case 계획 2026-12-28 실행(`S5-FULL-198`, `.198` §9: measurement 5 cases median AUTO 331,374 / CPU 328,583 / GPU-MAX 324,874 ms; 실제 취소 OK; S6는 `cancelled-run`으로 run 제외); S5는 NOT CLOSED 유지 — 다음 결정: S6 stop-after-N 옵션 대 더 작은 통제 데이터셋 + 임계값

## 블로커

- **실제 Windows acceptance** PARTIAL: 자동 프로브, LocalDumps 설정, images-only 재스캔, 신규 동영상 94,234개 전체 재스캔 PASS(baseline `D:\Temp\OpenCodeWork\msf_user_index_full_193\app`, exit 0, 27시간 29분, 280,120 스캔/98,225 분석/284 실패); `.194` VFR 꼬리 수정으로 실패 동영상 291개 중 189개 복구; `.195` 타임라인/컨테이너 수정으로 남은 102개 중 **79개 추가 복구**; `.196` 원점/강제 복구로 남은 23개 중 **21개 추가 복구**(명시적 강제로 부분 지문 18개); 마지막 초기화 없는 조각 2개는 휴지통 이동 후 cleanup 재스캔으로 제거(failed=0, 최종 baseline 280,460행/동영상 지문 97,575/매치 15,294); `.197` acceptance 재점검: GUI 테스트 7/7 PASS, 실제 GUI 기준선 복사본 로드 280,460행/9,169그룹/중복 파일 20,677/저장 매칭 15,294건(`D:\Temp\OpenCodeWork\accept_197`); 수동 육안 확인 잔여; `.198` 보기 모드 겹침 수정(`IconGridDelegate`, `view_mode_probe` 326 checks) PASS; 2026-12-28 `.198` 실제 GUI 로드/미리보기/선택/Test Mode/Tiles/List/Large/XL PASS(`accept_198\acceptance_198_summary.txt`); 사용자 수동 육안 확인 대기
- **적응형 디코드 AUTO**: `.185` 타입별 버킷을 RTX 3080 Ti에서 구현·검증; 추가 GPU가 없어 실제 내장/저성능 GPU 실기 검증 **DEFERRED (2026-12-21 사용자)** — 코드 개선은 계속 가능
- **Sparse production**: 기본은 `ExactnessPolicy::RefuseAll`/sequential 유지; `.187` G2 4K 증명 완료, `.193` G2 Gate/정책 검토는 **승격 없이** 완료(HEVC/AV1 gate 유지, H.264 후보 검증 opt-in 유지; 재검토 조건은 `docs/build-history/G2-exact-sparse-gate-review.ko.md`)
- **F-1 CONDITIONAL**: NVDEC production adoption **NO**
- GPU MAX share boost: 문서화된 gap

## 노드/판정 요약

| 영역 | 상태 |
|---|---|
| A / B / C / D / I | CLOSED / COMPLETE |
| E | CLOSED / NOT ACCEPTED(종결 당시 sparse exactness 미입증, RefuseAll 유지; .187 G2 증명 완료; .193 Gate 검토 완료, 승격 없음) |
| F-1 | CONDITIONAL (NVDEC production NO) |
| S0–S3 | CLOSED |
| S4 | CLOSED (기능 acceptance .112 + 제품 acceptance) |
| S5 | NOT CLOSED (XMP-REAL-001 부분; `.198` 실제 미디어 샘플 정상 완료 PASS; 전체 280k-tree 5-case 실행/취소, S6 제외; 임계값 대기) |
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
