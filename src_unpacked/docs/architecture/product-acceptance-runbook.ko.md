# 제품 acceptance 런북 / 체크리스트 (Search · Index · Comparison)

목적: 0.9.4 개발선의 **최종 제품 acceptance**(Search/Index/Comparison, 현재 `NOT ACCEPTED`)를 동일한 절차·기록 형식으로 수행하기 위한 실행 문서. 결과 기록은 `docs/build-history/<버전>.*`와 `docs/worklog/0.9.4.*`에 남기고, 이 문서는 절차만 정의한다.

## 0. 사전 조건

- 빌드: `--version`이 대상 빌드와 일치(Finder/Backend 동일). 실사용은 portable 또는 `build-windows-gpu\Release` 트리.
- 데이터: 실제 dataset 루트(예: `G:\Downloads\ss_twit`). 인덱스가 이미 있다는 전제와 없다는 전제(첫 스캔)를 구분해 기록한다.
- 도구: `%TEMP%\msf_scan.log`(수행 직전부터 누적), 상세 로그 JSON 저장(완료 팝업 → [상세 로그] → Save), 화면 항목은 스크린샷.
- 원칙: **추측 수정 금지** — crash 발생 시 `crash-response-runbook`으로 dump/PDB/로그를 먼저 수집한다.

## 1. Index (불러오기/인덱스) 체크리스트

| # | 확인 | 기대값 / 판정 신호 |
|---|---|---|
| I-1 | 불러오기(Load) 완료 | 목록이 점진적으로 채워지고 창이 반응(프리즈 없음). `msf_scan.log` `resultsApply`/`groupFill` 수치 |
| I-2 | 검색 시작/종료 시 목록 | **재구축(churn) 없음** — 스크롤·행 유지, 신규 그룹만 하단 추가(0.9.4.118+) |
| I-3 | 유령 그룹 부재 | 삭제 파일이 그룹 멤버로 남지 않음. `diskCleanup missing=N` 로그 존재(0.9.4.116+) |
| I-4 | 증분 fingerprint | 변경/신규 파일만 `analyzed`로 집계(`summary.analyzed` == 실제 변경 수) |
| I-5 | 백엔드 생존 | 킬/재시작 없음(62097 없음), `alive` 하트비트 정상 |
| I-6 | 상세 로그 요약 가독성 | 처리량 기준 라벨 표시(`처리량(분석 단계)`, `전체/신규 files/s`, 0.9.4.119+) |

## 2. Search (검색) 체크리스트

| # | 확인 | 기대값 / 판정 신호 |
|---|---|---|
| S-1 | 진행 표시 정확성 | analyzed/scanned/unchanged, 진행률·ETR이 실제와 모순 없음 |
| S-2 | 중지/재개 | Stop 후 부분 결과 유지(설계), 재시작 시 frontier 동작 |
| S-3 | analysis-failed/unchanged/modified 의미 | 상세 로그·상세정보가 저장 스키마와 일치(0.9.4.46+) |
| S-4 | 검증 모드(A/B/AB) | 상세 로그 `mode` == 요청 모드; AB 최종 패스는 한쪽 변경 쌍만(0.9.4.107+) |
| S-5 | 크래시/중단 내성 | 중단·재시작·백엔드 급사 시 UI 복구(자동 재개 1회, 0.9.4.73+) |
| S-6 | 요약 패널 | 총/읽기/인덱스/확인 쌍 수가 텔레메트리와 일치(monotonic) |

## 3. Comparison (비교/결과) 체크리스트

| # | 확인 | 기대값 / 판정 신호 |
|---|---|---|
| C-1 | 그룹/멤버/쌍 카운트 | `matchescandidates/pairs/groups` ↔ 화면 ↔ 상세 로그 요약 일치 |
| C-2 | 배지 의미 | `identicalContent`는 **전체 내용** SHA-256 동일일 때만(0.9.4.113+); 지각 동일과 구분 표기 |
| C-3 | 파생본/복사본 | 리사이즈·재압축본이 동일 그룹으로, 오탐 없음(0.9.4.106 fixture + 실데이터) |
| C-4 | reduction 표시 | 100.0% 표기 조건이 문서화된 의미와 일치 |
| C-5 | 정렬/필터 | 정렬 변경 시 재구축 정상, 검색 중 잠금 동작 |
| C-6 | 파일 액션 연동 | 삭제/이동 후 `delete/move/prune/forget` 로그와 목록 정합(0.9.4.105+) |

## 4. 판정과 기록

- 각 항목: PASS / FAIL(재현 절차 포함) / N-A(사유). FAIL은 즉시 수정 빌드 후보로 등록한다.
- 요약 수치(예: wall/analyzed/pairs)는 상세 로그 JSON과 1:1 대조하고 build-history에 수치를 남긴다(예: 0.9.4.118 실기 대조 형식).
- 최종 판정은 Search/Index/Comparison 각각에 대해 내리며, `NOT ACCEPTED`→`ACCEPTED` 승격은 세 항목 모두 PASS일 때만 한다(S4/S5 승격 조건과 동일 세션에서 갱신).

## 5. 참고 문서

- `docs/build-history/0.9.4.118.*` — churn 실기 대조 예시, `0.9.4.119.*` — 요약 라벨.
- `docs/architecture/crash-response-runbook.{ko,en}.md` — crash 대응.
- `docs/development-progress.{ko,en}.md` — 현재 큐/판정.

## 6. 재사용 가능한 대용량 baseline index (2026-12-26)

- 제품 index는 root별로 `<appDir>\Index\<folderId>\`에 영구 보관된다(`index.sqlite`, `video_cache.sqlite`, `metadata.json`, `Index\PerformanceProfile.ini`). folder id는 canonical root 경로에서 파생되며 `G:\Downloads\ss_twit`는 `825f6e53bf5cd543397e7b6c45258edd`다. 일반 재스캔은 행과 video cache를 재사용하므로 전체를 다시 색인하지 않는다.
- 빌드 간 비교를 위해 전체 데이터셋 baseline을 빌드 트리 밖에 하나 보관한다: `D:\Temp\OpenCodeWork\msf_user_index_full_193\app\Index\825f6e53bf5cd543397e7b6c45258edd`(0.9.4.193 default sequential/`RefuseAll`, all media). 완료된 baseline은 직접 재스캔하지 말고, warm/resume 비교 전에 후보 앱 디렉터리로 `Index` 폴더를 복사한다. 변경되지 않은 파일(size/mtime/quick hash)은 건너뛰고 video 지문은 `video_cache.sqlite`에서 재사용되므로 빌드 변경 비교에서 전체 동영상을 다시 디코드하지 않는다.
- cold/full 비교는 보관한 index를 새 앱 디렉터리로 복사해 스캔한다. engine version이 다르면 설계된 저장 쌍 재검증이 실행되고, cache format이 다르면 설계된 1회성 캐시 재구성이 실행된다. `MSF_VIDEO_SAMPLING=sparse-candidate`는 production과 cache identity를 공유하므로 보관된 production baseline에 섞지 않는다.
- 원본 사용자/빌드 index `build-windows-gpu\Release\Index\825f6e53bf5cd543397e7b6c45258edd`는 복사 기반 acceptance 스캔으로 변경하지 않는다.
- **baseline 완료(2026-12-27 03:58:06 KST):** `.193` `--scan G:\Downloads\ss_twit --media all` exit 0, 외부 **98,963,379.313 ms(27시간 29분 23초)**; `scanned=280120 added=98224 modified=1 unchanged=181611 removed=12 analyzed=98225 failed=284 candidates=1257814 groups=25999 indexedVideos=96950 videoCandidatePairs=1237848`; DB 280,120행(이미지 182,885 + 동영상 97,235; 동영상 지문 96,950; 동영상 `analysis_failed` 285행), 매치 15,294, video cache 93,879행, integrity `ok`; 해시는 `D:\Temp\OpenCodeWork\msf_user_index_full_193\baseline_manifest.sha256`(`index.sqlite` `1b7dd631...`, `video_cache.sqlite` `7c8b8ba0...`). 전체 상세: `docs/build-history/0.9.4.193.ko.md` §7.
- **`.ts`→`.mp4` 이름변경 후 baseline 갱신(2026-12-27 07:30:39 KST):** `.ts` 334개를 `.mp4`로 변경(충돌 1건 `video_ts.mp4`); videos 범위 증분 재스캔 exit 0, 외부 **1,838,858.922 ms(30분 38.9초)**; 이름변경 334개 중 328개 지문 성공, 6개 실패(손상된 MPEG-TS), 추가 신규 동영상 8개 성공; baseline 280,462행(이미지 182,885 + 동영상 97,577), 동영상 지문 97,286, 실패 291, 매치 15,294, cache 94,215행, integrity `ok`; 새 해시 `index.sqlite` `3513a895...`, `video_cache.sqlite` `422a1b22...`를 `baseline_manifest.sha256`에 기록.
- **`.194` 실패 동영상 복구(2026-12-27 08:37:15 KST):** 실패 동영상 행 291개를 1회 pending으로 되돌렸고(작업 복사본 `D:\Temp\OpenCodeWork\msf_retry_194\app`), `.194` GPU 실행 파일로 `--media videos` 재스캔: exit 0, 외부 1,286,101.560 ms(21분 26.1초), `scanned=97577 added=0 modified=189 unchanged=97286 analyzed=189 failed=102`; **189/291 복구, 102개 실패 잔여**(절단/timestamp 불일치 100 + 판독 불가/비디오 없음 2). baseline 갱신: 280,462행(이미지 182,885 + 동영상 97,577; 동영상 지문 97,475; 실패 102), 매치 15,294, cache 94,404행, integrity `ok`; 해시 `index.sqlite` `9b130fa5...`, `video_cache.sqlite` `d58b99df...` 및 retry 로그·경로 목록을 `baseline_manifest.sha256`에 기록.
- **`.195` 실패 동영상 복구(2026-12-27 11:05:05 KST):** 남은 실패 동영상 행 102개를 1회 pending으로 되돌렸고(작업 복사본 `D:\Temp\OpenCodeWork\msf_retry_195\app`), `.195` GPU 실행 파일로 `--media videos` 재스캔: exit 0, 외부 1,205,338.914 ms(20분 5.3초), `scanned=97577 added=0 modified=79 unchanged=97475 analyzed=79 failed=23`; **79/102 복구**(negative edit-list/pre-roll MP4 71 + MPEG-TS 5 + WebM 3; 23개 잔여: duration 불일치 4 + 절단/부분 17 + 초기화 없는 조각 2). baseline 갱신: 280,462행(이미지 182,885 + 동영상 97,577; 동영상 지문 97,554; 실패 23), 매치 15,294, cache 94,483행, integrity `ok`; 해시 `index.sqlite` `a80437a6...`, `video_cache.sqlite` `16e9392a...`, `metadata.json` `ec8b3278...` 및 `retry_195_*` 로그·경로 목록을 `baseline_manifest.sha256`에 기록.
- **`.196` 강제 복구(2026-12-27 12:03:51 KST):** 남은 실패 동영상 행 23개를 1회 pending으로 되돌렸고(작업 복사본 `D:\Temp\OpenCodeWork\msf_retry_196\app`), `.196` GPU 실행 파일로 `MSF_VIDEO_FORCE_INCOMPLETE=1` 아래 `--media videos` 재스캔: exit 0, 외부 981,474.071 ms(16분 21.5초), `scanned=97577 added=0 modified=21 unchanged=97554 analyzed=21 failed=2`; **21/23 복구**(원점 재시도 완전 복구 3 + 강제 부분 18; 초기화 없는 조각 2 잔여). baseline 갱신: 280,462행(이미지 182,885 + 동영상 97,577; 동영상 지문 97,575; 실패 2), 매치 15,294, cache 94,504행, integrity `ok`; 해시 `index.sqlite` `f25862c3...`, `video_cache.sqlite` `c04bd843...`, `metadata.json` `3fcd94b8...` 및 `retry_196_*` 로그·경로 목록을 `baseline_manifest.sha256`에 기록.
- **남은 실패 2개 정리(2026-12-27 22:00:43 KST):** `xOrjEU6bLsh7MmwY.mp4`, `41RyTfzZqUV3_-zD.mp4`를 휴지통으로 이동(2개, 2,146,321 B)한 뒤 `.196`으로 `--media videos` 재스캔: exit 0, 외부 1,303,777.885 ms(21분 43.8초), `scanned=97575 added=0 modified=0 unchanged=97575 removed=2 analyzed=0 failed=0`. baseline은 현재 280,460행(이미지 182,885 + 동영상 97,575; 동영상 지문 97,575; **실패 0**), 매치 15,294, cache 94,504행, integrity `ok`; 해시 `index.sqlite` `28716da3...`, `video_cache.sqlite` `c04bd843...`, `metadata.json` `85fb91a3...` 및 `cleanup_196_*` 로그·제거 경로 목록을 `baseline_manifest.sha256`에 기록.
- **강제 부분 리포트 마커 시드(0.9.4.197):** baseline meta `video_forced_partial_paths`에 `.196` 강제 복구 18개 경로를 시드(별도 `forced_partial_paths_196.txt`에도 복사); 인덱스 재작성으로 `index.sqlite` 해시 `a979cf6d...`(280,460행, 실패 0, 매치 15,294, integrity `ok`). 데이터 재스캔은 불필요하며 `baseline_manifest.sha256` 갱신. 상세 로그 리포트는 이제 `videos.forcedPartialFiles`를 통해 "강제 복구(부분 지문) 파일" 섹션에 경로를 표시한다.
