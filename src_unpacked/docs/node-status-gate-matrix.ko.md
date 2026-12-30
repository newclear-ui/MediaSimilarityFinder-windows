# Node Status / Gate Matrix — 0.9.4 개발선 통합 상태판

기준: `0.9.4.206` (사진 보기 크기 3단계(보통 64/크게 128/아주 크게 200) + 아이콘 폭을 따르는 그룹 설명, 아주 크게 256→200으로 QHD에서 한 줄 3개, 옛 `ui/groupView` 마이그레이션, `view_mode_probe` 333 checks, `ui_settings_test --tr-keys` 167; engine/DB/schema/cache/판정 불변).
이전: `0.9.4.205` (테마별 탐색기/파일 목록 텍스트 색(`color:@text` 명시) + DWM 네이티브 제목 표시줄/대화상자 테마, Classic 기본값 복원; `ui_usability_test` 105 -> 107 checks; `portable-release/` 갱신(Index/설정 보존); engine/DB/schema/cache/판정/기본 strict 정책 불변. `.204` 유지: Modern UI 색상 테마 8종: Indigo(기본)/System Sync(Windows 강조색 실시간 동기화)/Midnight Dark/Tangerine/Emerald/Chili/GitHub Dark/VS Purple, Classic 불변; Settings > General `colorThemeBox` + `ui/colorTheme`; `colorTheme_`/`themePalette_`/`nativeEvent` WM_SETTINGCHANGE; `check-dark.png`; `ui_usability_test` 91 -> 105 checks, `ui_settings_test --tr-keys` 158 -> 168; `portable-release/` 갱신(Index/설정 보존); engine/DB/schema/cache/판정/기본 strict 정책 불변. `.203` 유지: 이미지·동영상 중복 검색용 크기 적응형 하이브리드 아이콘: 16/24/32px 사진|영상 분할 필름 프레임, 48/64/128/256px 같은 장면 사진+필름 카드+에메랄드 `=` 배지; `app.ico`=`backend.ico` 바이트 동일, 256px PNG 쌍 동일; `ui_usability_test` ICO 7프레임 구조 검사(89 -> 91 checks); `portable-release/` 갱신(Index/설정 보존); engine/DB/schema/cache/판정/기본 strict 정책 불변. `.202` 유지: 작업 관리자·탐색기·창·트레이 앱/백엔드 아이콘 통일: `backend.ico`=`app.ico`, `backend-icon-256.png`=`app-icon-256.png` 바이트 동일; GUI/Backend 실행 파일·창/트레이 아이콘 일치; `ui_usability_test` 87 -> 89 checks; `portable-release/` 갱신(Index/설정 보존); engine/DB/schema/cache/판정/기본 strict 정책 불변. `.201` 유지: 깨진 이미지·동영상 복구 옵션 `ui/recoverBroken` 기본 ON + 비차단 추천 창, 실패 파일 감지 `brokenFilesFound`/`BROKEN_FILES`, 복구 스캔(동영상 부분 지문·이미지 FFmpeg 허용 fallback), 트레이 `app.ico` 교체, 아이콘 콘셉트 검토; CPU 146/146, GPU 147/147. `.200` 유지: Modern UI 2차: QPainter 플랫 벡터 아이콘 세트 `gui/icons.h`(Play/Pause/Stop/Eye/FolderOpen/ShieldCheck/FileText/Flask/Sliders/HelpCircle/Grid/List)로 Modern 이모지/문자 라벨 대체, Classic은 아이콘 제거 후 기존 문자+이모지 라벨 복원; `app.ico`/`backend.ico` + 256px PNG와 12px `check.png`/`chevron-down.png` 갱신; 툴바를 명시적 4–8px gap·구분선으로 재그룹화; 테두리 전용 `:focus`; Monitor ON 단색 초록·Test Mode ON 단색 indigo를 hover/focus에서도 유지; Search Log 준비 스타일은 테두리형 액션; `ui_usability_test` 51 -> 73 checks; CPU 146/146, GPU 147/147; engine/DB/schema/cache/판정 불변. `.199` 유지: Modern UI 1단계 접근성 개선: 의미 색/형태 토큰, 읽기 쉬운 tonal 비활성 선택 `#e0e7ff`/`#312e81`(>=4.5:1), 버튼·툴버튼·입력·체크박스 키보드 포커스 상태, 아이콘 전용 컨트롤 접근성 이름, Modern 표 형식 숫자; Classic·Modern 모두 유지; `ui_usability_test` 32 -> 51 checks; CPU 146/146, GPU 147/147; engine/DB/schema/cache/판정 불변. `.198` 유지: 그룹 그리드 보기 전환 겹침 수정: `IconGridDelegate`가 셀을 뷰 요청 아이콘 크기로 유지, `view_mode_probe` 326 checks (201 -> 326), 리스트 → 큰 아이콘 / 아주 큰 아이콘 항목 겹침 수정; `.197` 유지: 상세 로그 리포트에 강제 복구(부분 지문) 파일 목록 표시: `VideoDecoder::forcedIncomplete()` → `VideoBuildStats`, 인덱스 meta `video_forced_partial_paths` 영속, additive telemetry `videos.forcedPartialFiles`, GUI 다이얼로그 경로 목록; 기준선에 `.196` 강제 파일 18개 시드; 최종 baseline 280,460행/동영상 지문 97,575/실패 0/매치 15,294; CPU 146/146, GPU 147/147. `.196` 유지: 디코드 첫 프레임 원점 재시도 + 명시적 `MSF_VIDEO_FORCE_INCOMPLETE=1` 부분 지문 opt-in; 남은 실패 동영상 23개 재시도로 21개 복구(원점 재시도 3 + 강제 부분 18; 초기화 없는 조각 2 잔여) 후 그 2개를 휴지통 이동, cleanup videos 재스캔 removed=2·analyzed=0·failed=0; 최종 baseline 280,460행/동영상 지문 97,575/실패 0/매치 15,294; CPU 146/146, GPU 147/147. `.195` 유지: 재생 가능한 실패 동영상의 타임라인/컨테이너 기준 수정: `VideoDecoder::open()`이 Matroska 트랙별 `DURATION`을 더 긴 오디오 duration보다 우선하고 컨테이너/비디오 duration이 일치하는 negative edit-list/pre-roll MP4를 첫 비디오 패킷 PTS에 고정; `framesAt()`/`frameAtColor()` 첫 탐색 1초 lookback으로 MPEG-TS SPS/PPS 확보; `video_complete_test`에 `videotrack_duration.mkv` 회귀 추가; 실패 동영상 102개 재시도로 79개 복구(negative pre-roll MP4 71 + MPEG-TS 5 + WebM 3; 23개 잔여: duration 불일치 4 + 절단/부분 17 + 초기화 없는 조각 2); baseline 280,462행/동영상 지문 97,554/실패 23/매치 15,294; CPU 146/146, GPU 147/147. `.194` 유지: VFR 꼬리 완전성 수정: `VideoDecoder::framesAt()` 꼬리 허용치가 마지막 디코드 프레임 표시 끝(`PTS + AVFrame::duration × stream time base`) + slack을 사용; 마지막 프레임이 긴 정상 VFR/GIF 계열 동영상은 지문 생성, 절단/손상 파일은 계속 실패; `video_complete_test`에 long-tail GIF 회귀 추가; 실패 동영상 291개 재시도로 189개 복구(102개 손상/절단/판독 불가 잔여); baseline 280,462행/동영상 지문 97,475/실패 102/매치 15,294; CPU 146/146, GPU 147/147. `.193` 유지: MSVC /W4 경고 기준 도입: 프로젝트 C++ 경고를 /W4로 올리고 CRT/u8path deprecation만 억제, src/GUI/tests 프로젝트 경고 전부 수정, Release assert 무력화 테스트 활성화 및 monitor_test usable hash 수정, CPU /W4 빌드 프로젝트 경고 0. `.192` 유지: UI 테마 헬퍼 분리(gui/theme.h, mainwindow.cpp 5,869→5,747; cancel-consistency pumpFor 경합 수정). `.191` 유지: 테스트 임시 경로·정리 정책 정리: 공용 `tests/test_support.h`에 `testWorkRoot`/`testWorkPath`(`D:\Temp\OpenCodeWork` 우선, 시스템 temp fallback)와 경로 가드 `removeTestPath` 추가; 테스트에서 `temp_directory_path`·고정 `D:/Temp`·`remove_all`/`remove`를 헬퍼로 이전, 테스트 소유 `msf_*` 경로 밖 삭제는 abort. `.190` 유지: 테스트 하네스·경계 검증 정리: 공용 `tests/test_support.h`의 `runTestCommand`가 픽스처 ffmpeg 호출을 `std::system` 대신 `msf::captureSilent`로 실행하도록 20개 테스트 파일 이전; `video_sparse_4k_test`에 빈 target·시작 전 취소·EOF 초과 target 거부와 출력 초기화 검사 추가. `.189` 유지: 스크립트·빌드 신뢰성 정리: `prepare_dataset.ps1`과 validation `e1`/`e2a`가 기존 파일/root를 `safe_remove.ps1`로 휴지통 이동, e2a는 `D:\Temp\OpenCodeWork` 스테이징, `-FingerprintOnly`는 sibling fingerprint 파일 보존; CPU/GPU 빌드 스크립트는 병렬 빌드 실패 시 `--parallel 1`로 1회 재시도; `video_sampling_e2e_test.cpp`는 `MSF_BUILD_VERSION` 사용. `.188` 유지: G2 테스트 PATH 전체 FFmpeg 인코더 탐색·정규 빌드 실행, CI FFmpeg 준비/정규 GPU 워크플로, 포터블/백업 규칙, 문서 드리프트 정리. `.187` 유지: G2 exact sparse 4K H.264/HEVC/AV1 패리티/fallback 증명, 149 checks, 219/1,000 필드 동일. post-`.193` 문서 전용 G2 Gate/정책 검토 완료(**승격 없음**): HEVC/AV1 gate, opt-in 전용 H.264 후보 검증, 기본 `ExactnessPolicy::RefuseAll`/sequential 유지; 5회 cold 통계 기록(`docs/build-history/G2-exact-sparse-gate-review.*`); engine 1.5.2/DB 1.0.6/schema 9/cache 11/판정 불변; CPU CTest 146/146, GPU CTest 147/147)
최종 갱신: 2026-12-30

## 이 문서의 역할

**이 문서는 사실의 원본이 아니라 인덱스다.** 상태와 판정만 한 장에 모으고,
근거 수치와 상세 계약은 각 원본 문서로 연결한다.

| 계층 | 원본 문서 | 역할 |
|---|---|---|
| 방향 · 의존관계 | `development-roadmap.{ko,en}.md` | Node 정의, 선행조건, 경계 |
| 현재 실제 위치 · blocker | `development-progress.{ko,en}.md` | 실행 상태, 회복 이력 |
| 실행 계약 | `docs/implementation-briefs/<Node>-*.{ko,en}.md` | 설계/구현 계약 (활성 Node) |
| 기술 구조 | `docs/architecture/*.md` | 아키텍처 |
| 변경 증거 | `docs/build-history/<version>.{ko,en}.md` | 버전별 실제 변경·측정 |
| 판단 계보 | `docs/worklog/0.9.4.{ko,en}.md` | 왜 채택/기각했는가 |

같은 숫자와 판정을 여러 문서에 복사하지 않는다. 아래 표에서 의아한 항목이 있으면
**해당 원본 링크로 내려갈 것.**

## 읽기 순서 (OpenCode / ChatGPT 에이전트 세션 시작 시)

1. **`docs/state/current.{ko,en}.md`** — 80줄 현재 상태 요약 (필수)
2. **`development-progress.{ko,en}.md` 의 Active Build Queue 절** (필수)
3. **이 문서** — 노드/Gate 상세가 필요할 때
4. `development-roadmap.{ko,en}.md` — 방향 변경 시
5. 활성 Node의 `docs/implementation-briefs/<Node>-*.md` — 작업 착수 시
6. 필요한 `docs/architecture/*.md`
7. 관련 `docs/build-history/` + `docs/worklog/` + `docs/version-index.md` — 해당 작업 시
8. source / test

> 완료된 버전별 상세는 필요할 때 `docs/development-progress-detail.{ko,en}.md` 를 참조한다.

> **`src_unpacked/AGENTS.md` 작업 규칙**: 소스를 변경하기 전에 위 1~2를 반드시 읽고,
> 현재 Gate가 허용하지 않는 Node를 먼저 시작하지 않는다.
> 특히 `development-progress`의 Active Build Queue가 현재 작업의 실행 우선순위를 결정한다.
> **진척 동기화 규칙**: Node/Build의 구현·검증·판정·Gate·다음 작업이 변경되면 `development-progress.ko.md` / `.en.md`를 즉시 갱신한다. 이 문서는 완료된 상세 증거의 저장소가 아니라 현재 실행 상태의 최신 진입점이어야 한다.

## 판정값 정의 (진행률 %를 쓰지 않는다)

이 프로젝트는 구현 80%인데 정확성 실패, 코드 100%인데 acceptance 미완료인 상태가
실제로 발생한다. 따라서 % 대신 상태값과 Gate로 기록한다.

| 상태값 | 의미 |
|---|---|
| `NOT STARTED` | 착수하지 않음 |
| `DESIGNED` | 설계 확정, 구현 미착수 |
| `IN PROGRESS` | 구현/검증 진행 중 |
| `PASS` | 검증 통과 |
| `CONDITIONAL` | 조건부 채택. 전제 조건 미충족 시 production 채택 불가 |
| `DEFERRED` | 보류. 재개 조건이 별도로 존재 |
| `NOT ACCEPTED` | 현재 조건에서 성공하지 못함. 폐기가 아님 |
| `CLOSED` | 종료. 다음 Node로 진행 가능 |
| `COMPLETE` | 종료. 회귀 가능성은 남음 |

---

## 본선 — Main Development Nodes

선행관계: `A → B → C → D → I → E → F → G → H`

| Node | 목적 | 사전 설계 | 선행조건 | 구현 | 빌드/검증 | 현재 판정 | 정체 원인 | 해결/결론 | 다음 Gate | 상세 |
|---|---|---|---|---|---|---|---|---|---|---|
| **A** | Foundation / 용어 / instrumentation | 완료 | — | 완료 | PASS | **CLOSED** | — | GPU 추상화 `GpuBackendKind{Auto,Cuda,Cpu}`, `MSF_ENABLE_GPU`+`MSF_GPU_BACKEND`, build 명명 분리, `MeasureState` 6종, `decodedFrames`/`sampledFrames` 분리, 미측정=0 금지 | B | `implementation-briefs/A-foundation-terminology-instrumentation.*`(참조 계약), `build-history/0.9.4.0.*`, `architecture/resource-scheduling.*`, `architecture/gpu-backend-roadmap.*` |
| **B** | Adaptive Scheduler | 완료 | A | 완료 | PASS | **CLOSED** | 고정 50:50 배분 | capability + calibration + 실시간 부하 + throughput + queue + transfer cost 기반 동적 배분. GPU 사용률 수동 설정 제거 | C | `implementation-briefs/B-adaptive-scheduler.*` |
| **C** | Calibration / INI Performance Profile | 완료 | B | 완료 | PASS | **CLOSED** | calibration 수명주기 경계 | C1 Profile Foundation → C2 Initial → C3 Opportunistic → C4 Gate. live runtime state가 항상 우선 | D | `implementation-briefs/C-calibration-profile.*` |
| **D** | Pipeline / Queue Optimization | 완료 | C | 완료 | PASS | **CLOSED** | 실제 병목 비중이 0.044 %에 불과 | bounded walker queue, transfer stall 해소. D3+D4 addressable ceiling 0.044 % → 추가 최적화 보류 | I | `implementation-briefs/D-pipeline-queue.*` |
| **I** | Analyze / Matching Performance | 완료 | D | 완료 | PASS | **COMPLETE** | 전체 wall time의 98.62 %가 analyze | I-2 production 경로 완료. decode 94.90 %가 실제 병목이며 decode 1/20 (open+factory 89.54 %) | E | `implementation-briefs/I-decode-once-resize-twice.*`, `I-shared-wic-source*.{ko,en}` |
| **E** | Adaptive Video Decode Planner | 완료 | I | 완료 | **정확성 실패** | **CLOSED** | sparse exactness | E-2A/E-2B "exact" 수치가 자기참조였음(같은 `av_seek_frame`+`avcodec_flush_buffers` 손실 공유). production from-zero 포함 첫 측정에서 4K H.264 1개 실제 불일치, sparse는 end-to-end +17.38 % 느림 → **`ExactnessPolicy::RefuseAll` 기본값**, production 전 파일 Sequential. `.187` G2 증명 완료; post-`.193` Gate/정책 검토 완료·승격 없음(gate·기본 정책 유지; 재검토 조건은 `build-history/G2-exact-sparse-gate-review.*`) | F | `build-history/0.9.4.42.*`, `implementation-briefs/E-*.{ko,en}` |
| **F** | Hardware Video Decode Backend | pre-register | E | NVDEC 조사 | **exactness FAIL** | **CONDITIONAL** / **PRODUCTION ADOPTION = NO** | NVDEC mismatch. dataset 14개 중 13개가 file-start IDR 인데 **1360x0808 가 20/20 mismatch**, 확인된 IDR 에서 재시작해도 **20/20**. 1080x1920 도 1/20. NVDEC 은 frame당 **2.1배 느림**(CPU 4.438 s vs NVDEC 9.397 s, 870f) | `exactnessVerified` 를 `Safe` 의 필수조건으로 도입. `Unsafe`/`Unknown` 은 CPU fallback 으로 collapse. **F-2 production integration 금지.** 1360x808 root cause 는 `INCONCLUSIVE` | 1.0 HW phase (Vulkan 이후) | `implementation-briefs/F-random-access-safety.*`, `F-hardware-video-decode-backend.*`, `build-history/0.9.4.43.*` |
| **G** | Additional GPU Backends | pre-register | 1.0 라인 | 미착수 | — | **DEFERRED** | 1.0 이후로 연기(CPU+CUDA 안정화 후 Vulkan roadmap, HW/라이브러리는 Vulkan 지원 완료 이후) | Intel Level Zero / AMD HIP/ROCm / Vulkan 은 독립 backend 후보. **아키텍처는 NVIDIA 전용으로 고정하지 않음** | 1.0 라인 개시 후 | `development-roadmap.ko.md` Node G |
| **H** | Regression / Stability / Performance Validation | — | G | 미착수 | — | **NOT STARTED** | 1.0 라인 대기(G 이후) | — | — | `development-roadmap.ko.md` Node H |

> **Node G/H 관련 유지 규칙**: 다른 hardware decode backend 를 추가하려면 codec /
> profile / pixel-format / bit-depth / capability 맵, 시간축 seek 와 frame mapping,
> decode 오류 fallback 이 필요하다. **단계적 기능 추가가 아니라 착수 조건이며,
> NVDEC 문제로 인해 이 조건을 충족한 backend 는 아직 없다.**

---

## S 트랙 — Validation / Benchmark Track

본선 A~H 와 **병렬 트랙**이다. 서로의 Gate 에 의존하지 않으며, 검증/측정 계층만
담당한다. 트랙 통합 계약은 `docs/implementation-briefs/S-validation-benchmark-track.{ko,en}.md`,
설계 권위는 `docs/architecture/benchmark-telemetry-roadmap.{ko,en}.md` 다.

선행관계: `S0 → S1 → S2 → S3 → S4 → S5 → S6 → S7 → S8`

| Node | 목적 | 선행조건 | 구현 | 빌드/검증 | 현재 판정 | 정체 원인 | 해결/결론 | 다음 Gate | 상세 |
|---|---|---|---|---|---|---|---|---|---|
| **S0** | 설계 확정 / pre-register | — | 완료 | PASS | **CLOSED** | — | Run=한 mode 의 한 측정, Suite=같은 dataset/media scope 의 mode 묶음. Search Index 와 Benchmark index/cache 분리 | S1 | `architecture/benchmark-telemetry-roadmap.*` |
| **S1** | Console entry foundation | S0 | 완료 | PASS | **CLOSED** | — | CLI 파싱 계층. production 검색 엔진과 별도 엔진 없음 | S2 | `development-progress.*` |
| **S2** | Run / Suite benchmark core | S1 | 완료 | PASS | **CLOSED** | — | ordering/status 집계/취소/결과 보존. injected `BenchmarkExecutor` 로 production scan 경로 재사용 | S3 | `architecture/benchmark-telemetry-roadmap.*` |
| **S3** | Benchmark storage isolation | S2 | 완료 | PASS | **CLOSED** | — | `runs.jsonl` append-only journal. `summary.json` 은 파생이며 권위 아님. `kBenchmarkSchemaVersion` 9 | S4 | `implementation-briefs/S4-*`, `S5-*` |
| **S4** | GUI Detailed Logging | S3 | 구현 완료 | **기능 acceptance PASS (0.9.4.112) + 실기 렌더링 확인 + 제품 acceptance ACCEPTED** | **CLOSED** | — (연동 조건 충족으로 2026-10-18 Work Log에서 CLOSED 선언) | S4 semantic reset 반영. `TelemetryPurpose{UserDiagnostic,Benchmark}` 로 GUI/CLI 분리. GUI 문자열 `[Benchmark]`→`[Detailed Logs]`. 저장/종료 acceptance 자동화 PASS(.112), 실기 렌더링 확인, 제품 acceptance ACCEPTED로 최종 CLOSED | S5 | `implementation-briefs/S4-gui-diagnostic-logging.*`, `architecture/gui-diagnostic-logging.*` |
| **S5** | Console benchmark execution | S4 계약 | infra 완료 + `.126` recover CLI | **XMP-REAL-001 7 cases 21 modes SUCCESS (부분 측정); `.198` 실제 미디어 샘플 정상 완료 코호트 PASS(6+24 cases, 18+72 mode results SUCCESS; `.198` §8); `.198` `S5-FULL-198` 전체 280k-tree 5-case 계획 실행(measurement 5 cases median AUTO 331,374 / CPU 328,583 / GPU-MAX 324,874 ms; 실제 취소 정상; S6는 `cancelled-run`으로 제외; `.198` §9)** | **NOT CLOSED** | 임계값 + S6 호환 측정 계획(stop-after-N 옵션 대 더 작은 통제 데이터셋) 대기 | `runConsoleBenchmark()` 가 S3 `BenchmarkSession` + S2 `BenchmarkRunner` 재사용. `QCoreApplication` 사용으로 platform plugin 불필요. `.126` `--benchmark-recover`로 강제 종료 suite의 summary 재생성 가능. GATE OPEN이나 정상 완료 cohort·임계값이 없어 CLOSED 불가 | S6 | `implementation-briefs/S5-console-benchmark-execution.*` |
| **S6** | Data-mining automation / measurement gate | S5 | gate 준비 | **실측 미실행** | **NOT STARTED** | 실측 dataset 필요 | threshold 는 **여전히 미정**. 보고된 조건만 만족할 뿐 임계 미정의 | S7 | `implementation-briefs/S6-data-mining-automation.*`, `S6-measurement-gate.*` |
| **S7** | Help / usability | S6 | 미착수 | — | **NOT STARTED** | — | — | S8 | — |
| **S8** | Full verification / release gate | S7 | 미착수 | — | **NOT STARTED** | — | — | — | — |

> **Benchmark 와 Telemetry 는 동의어가 아니다.** GUI `[상세 로그]` 는
> `TelemetryRecorder/UserDiagnostic`, CLI `--benchmark` 는
> `TelemetryRecorder/Benchmark` 다. 서로 자동 주입하지 않는다.

---

## 현재 초점 / Current Focus

```text
기준선           0.9.4.198 (CPU CTest 146/146, GPU CTest 147/147)
활성 상태        프로세스 분리 P1–P4 완료 + G4/G6 검증 완료(.111) + S4 저장/종료 acceptance 완료(.112) + 독립 감사 B1~B3·B7 반영(.113) + 불러오기/검색 시작 크래시 핫픽스(.114/.115) + 유령 그룹 자동 정리(.116) + 대량 결과 적용 정지 제거(.117) + churn 제거(.118) + 처리량 표기 명확화(.119) + GUI-less 복구·런북(.120) + 상세정보 폭주 수정(.121) + 우클릭 경로 I/O 제거(.122) + 뷰모드 플레이크 수정·PDB·덤프(.123) + 주석 정정(.124) + 파이프 유실 방지·color_thumb 확정(.125) + recover CLI(.126) + Test Mode XMP 회귀(.127) + 디코드 공유 소스 통합(.128) + 자동(AB) 라이브 매치 유실 수정(.129) + 매치 베이스라인 자가치유(.130) + 표시 집합 카운터 통일(.131) + Load 검색 요약 채움(.132) + CPU 지표 교정(.133) + 빠른 재스캔+강제 재검증(.134) + Test Mode 차이·채택(.135) + 미리보기 게이지(.136/.137) + 셀 폭 텍스트(.138) + EXE 아이콘+정렬 개편(.139) + 스캔 시작 미리보기 유지(.140) + 목록·선택 유지(.141) + 화면 동결(.142) + 변경 쌍 제거·조용한 재적용(.143) + 실패 파일 사유(.144) + 합계 실패 수(.145) + 정렬 표시 일치·단일 인스턴스(.146) + None 순서 기억(.147) + 재검증 배치 누락 수정(.148) + 불러오기/재검증 단일 슬롯(.149) + 날짜 정렬(.150) + 감사 지적 결함 수정(.151) + 지시 재검토 결함 수정(.152) + P1-A·P1-B 종료 경로 수정(.153) + 킬 내구성 D1 crash marker 구현(.154) + decodedFrames 정직화(.155) + V 동영상 탭 1차(.156) + 썸네일 수정·AV1(.157) + D3D11VA/SW 적응형 영상 디코드 AUTO(.184) + 타입별 디코드 버킷·실제 타입별 사용 기록(.185) + Modern UI 테마·클래식 UI 유지(.186) + G2 exact sparse 4K H.264/HEVC/AV1 패리티/fallback 증명(실행기 HW/SW 100% 패리티, H.264 후보 지문 동일, HEVC/AV1 명시적 fallback, 219/1,000 필드 동일; 기본 RefuseAll/sequential은 Gate 대기 유지) (.187) + 검증·규칙 정합성 정리(G2 테스트 PATH 인코더 탐색, CI FFmpeg 준비·정규 GPU 워크플로, 포터블/백업 safe_remove 회전, check_docs vcpkg/cache 검사, 문서 드리프트 정리) (.188) + 스크립트·빌드 신뢰성 정리(dataset/validation 스크립트 safe_remove, e2a D:\Temp\OpenCodeWork, -FingerprintOnly 보존, 병렬 실패 시 1회 parallel-1 재시도, video_sampling_e2e_test 빌드 버전 매크로) (.189) + 테스트 하네스·경계 검증 정리(20개 테스트 captureSilent 픽스처, sparse 거부/취소/EOF 경계) (.190) + 가드된 테스트 작업 루트/정리 정책(D:\Temp\OpenCodeWork 우선, 가드된 removeTestPath, 테스트 전반 이전) (.191) + UI 테마 헬퍼 분리(gui/theme.h, mainwindow.cpp 5,869→5,747; 동작 유지, cancel test 경합 수정) (.192) + MSVC /W4 경고 기준(프로젝트 경고 정리, assert 활성 테스트, CPU 경고 0) (.193) + G2 Gate/정책 검토 완료 문서 전용(post-.193; 승격 없음: HEVC/AV1 gate, opt-in 전용 H.264 후보 검증, 기본 RefuseAll/sequential 유지; 5회 cold 통계 기록); 제품 acceptance ACCEPTED(18/18, 2026-10-18) → S4 최종 CLOSED → S5 GATE OPEN
다음             실제 Windows acceptance(PARTIAL: PDB/LocalDumps/Test Mode/미리보기/Tiles 자동 PASS; 사용자 데이터셋 images-only 재스캔 복사 index PASS 182,885 스캔/4,609 분석/0 실패; 전체 사용자 데이터셋 baseline 재스캔 PASS — 재사용 baseline D:\Temp\OpenCodeWork\msf_user_index_full_193\app, exit 0, 27시간 29분, 280,120 스캔/98,225 분석/284 실패, 매치 15,294; .ts→.mp4 이름변경 334개(충돌 1건 video_ts.mp4) + videos 범위 증분 재스캔 PASS — exit 0, 30분 39초, 97,577 스캔/336 추가/6 실패, 추가 신규 동영상 8개 색인; .194 VFR 꼬리 수정으로 실패 동영상 189/291 복구(102개 손상/절단/판독 불가 잔여), baseline 280,462행/동영상 지문 97,475/실패 102/매치 15,294; .195 타임라인/컨테이너 수정으로 79/102 복구(23개 잔여: duration 불일치 4 + 절단/부분 17 + 초기화 없는 조각 2), baseline 280,462행/동영상 지문 97,554/실패 23/매치 15,294; .196 디코드 원점 재시도 + 명시적 강제 복구로 21/23 복구(원점 재시도 3 + 강제 부분 18; 초기화 없는 조각 2 잔여 후 휴지통 이동·cleanup 재스캔 removed=2·failed=0), 최종 baseline 280,460행/동영상 지문 97,575/실패 0/매치 15,294; 잔여 수동 육안) → 최종 Search/Index/Comparison acceptance → S5 반복 측정 + S6 gate (G2 Gate 검토 완료 post-.193: 승격 없음; 기본 RefuseAll/sequential 유지)
G4/G6 검증 완료  G4: 스트레스 PASS — 3초 소비자 정지에서 무손실(갭 0·600건 전달)·무교착·RSS 유계(20/20/21 MB). 결함 미확정(설계 검토: GUI→Backend pending 상한, Backend→GUI 백로그=산출물 크기).
                 G6: 실결함 2건 수정 — 종료 3 s 고정 지연(3049→6 ms, `waitForFinished` 핸들 대기 + 재진입 차단) + Job Object Win32 반환값 검사/로그. 부모 급사 E2E: Job이 웨지 백엔드 회수, `--no-job` 대조군 생존으로 필수성 입증.
S4 저장/종료      실결함 수정 — 부분/0바이트 기록을 성공으로 표시하던 오판 제거(`saveDetailedLogTo`, 정확한 바이트 수). 실버튼→파일 피커→기록→상태 E2E PASS(`save=ok`, 3회 반복). 화면 렌더링 육안은 headless "하지 않음" 기록 유지. 제품 acceptance ACCEPTED로 연동 조건 충족 → 최종 CLOSED.
감사 B1~B3·B7    B1(FAIL 재현): 배지가 크기+앞 64 KiB quick hash만 비교 → 뒤가 다른 파일 `identical=true`. 수정: quick hash는 후보 게이트로만, 통과 쌍은 전체 내용 SHA-256 동일성(파일당 1회 메모, 512 MiB 초과 배지 생략; 빠른 로드 동일 계약). 검증 중 데이터 레이스 1건 발견·수정(16 샤드 동시 삽입 → `std::mutex`). 비용 실측: 추가 읽기 약 1.5 GiB/전체 스캔(사용자 인덱스). B2: 설정→수신 텔레메트리 `"mode":"A"/"B"` round-trip 테스트. B3: no-FFmpeg 구성 lane SKIP(exit 0) 검증. B7: S4 행·체인 문구 정합화.
핫픽스 .114/.115  .114: 사용자 실기 크래시(불러오기/검색 시작, exit code 62097) — `loadMatches` 메모의 맵 내부 참조 반환(UAF) 수정(값 반환) + 필드 규모 회귀 테스트(3,000쌍).
                 .115: 62097의 정체 확정(`KillProcessExitCode=0xf291` = 슈퍼바이저 kill). D1(.113 회귀): `loadIndex`가 IPC 이벤트 스레드에서 동기 실행 + 배지 확인의 후보 파일 읽기(~1.5 GiB) → health timeout → terminate(무효) → kill. D2(잠복): `spawn()`이 `escTimer_` 미중지 → 잔존 타이머가 새 백엔드를 사유 없이 kill(자기 유지 루프). 잔존: Load 행의 quick-hash-only 배지. 수정: Load QThread 비동기화 + `escTimer_.stop()` + rows `m.contentIdentical`; 테스트 Test 1b/3c(수정 전 FAIL 재현), checks 39→45. 실기 확인 완료(2026-10-17: 스캔·불러오기 킬 0건).
유령 그룹 .116     사용자 보고: 그룹 275(대표 Keren1286444-…) — 삭제된 유사 파일이 목록에 유령 멤버로 잔존(크기 0·상세 공란), 재스캔으로도 미제거. 원인: 스캔 삭제 정리가 `Database::remove()`(files 행만)라 matches·thumbs 잔존. 수정: `forgetRows`+`forgetNoTransaction`(스캔 트랜잭션 내 정리), `removePath`→`forget`, `cleanupMissingOnDisk`(매치 엔드포인트 존재 검증→정리+로그; 오프라인 무동작)를 불러오기·스캔 quick-load에서 자동 실행. 테스트 FAIL-first(exit 29)→PASS. 실기 육안 확인 필요.
대량 적용 .117     프로브 실측(9,055그룹): 동기 결과 적용 **609.7초**(프리즈) → **applyMs 84ms + 18.1초 비동기 채우기(틱 91)**. 원인 3건: rebuildGroups 동률 정렬의 경로당 FILE_META 요청(캐시 미스; 루프백 ffprobe 폴백 — 1,000그룹 65.9초), fillPair 동기 대량 채우기, thumbCatchUpVisible 전 행 visualItemRect. 수정: `filePixels` 캐시 전용, `GroupFillJob` 지연(800행 초과/100행 턴/세대 취소/앵커 복원), catch-up 가시 창 한정, `resultsApply`/`groupFill` 계측. 회귀 프로브 `group_fill_probe`(수정 전 FAIL). 실기 확인 필요(점진 채우기·반응성).
현재 판정        .105의 파일 조작·미리보기·인덱스 로그와 .106 배지/실프로세스 IPC는 실기 증거 대기(현장 GUI acceptance 잔여).
                 Search/Index/Comparison = ACCEPTED(18/18, 2026-10-18); S4 최종 CLOSED; XMP = CONDITIONAL(실파일 decode·verdict·session 증거 확보, full-corpus 잔여);
                 color_thumb 현행 유지 확정(사용자 확인); S5 GATE OPEN(부분 측정) / S6 NOT STARTED(임계값·비교 표본 대기).
측정            Fast(A) 사용자 데이터셋 run=1 측정은 2026-10-15 Work Log/DBV §7.3에 기록됐으나 비교 조건에 교란 요인 존재.
                 Auto(AB) 실측 2026-10-16 완료(변경 64, verify 1회) — 최종 패스 의미·반복 수는 후속. CUDA 미가용 기록은 build/runtime 조건 확인 필요.
잔여 위험        thumbCatchUpVisible()의 매 tick 전체 목록 순회는 correctness blocker가 아닌 후순위 성능 위험.
                 원래 .72 dump의 정확한 crash caller는 PDB 부재로 미확정; 새 crash 때 runbook으로 증거 보존.
```

**S4 acceptance 가 막히지 않는 이유**: 이 환경은 headless 이며, 결과 다이얼로그의
실제 화면 렌더링은 시각적으로 검증하지 못했다. 이는 "하지 않음"으로 기록하며
"통과"로 주장하지 않는다.

## 보류 / 금지 / 재개 조건

```text
sparse seek production 재개          DEFERRED — G2 4K H.264/HEVC/AV1 패리티/fallback 증명 완료(.187); Gate/정책 검토 완료·승격 없음(post-.193); HEVC/AV1 gate와 기본 RefuseAll/sequential 유지; 재검토 조건은 build-history/G2-exact-sparse-gate-review.*
NVDEC production adoption            PRODUCTION ADOPTION = NO — F-1 CONDITIONAL
F-2 production integration           금지 — F-1 exactness 조건; D3D11VA(.170)는 부분 try-HW-fallback-SW이며 전체 F-2 채택이 아님
1360x808 mismatch root cause          INCONCLUSIVE — video cohort 로 재검토
Intel/AMD/Vulkan backend              착수 조건 미충족
color_thumb production correction    NOT PERFORMED — R1 fixture/skip 완료(.113); 현행 유지 확정(사용자 확인)
XMP production acceptance            CONDITIONAL — fixture PASS, coverage/regression 없음
vcpkg 이동                            하지 않음 (project-local 유지)
```

## 상태값이 다른 살아 있는 후보

이 표에는 **판정 상태만** 적는다. 수치·조건·재검토 시점은 원본에 있다.

| 후보 | 상태 | 원본 |
|---|---|---|
| `ExactnessPolicy::RefuseAll` (E) | 채택 — production 전 파일 Sequential | `build-history/0.9.4.42.*` |
| sparse seek | `NOT ACCEPTED` — 재검토 조건 명시됨 | `build-history/0.9.4.42.*` |
| sparse candidate (0.9.4.183, opt-in) | **검증 모드 PASS** — 기본 채택 보류(`RefuseAll`/sequential 유지; post-.193 Gate 검토 완료·승격 없음) | `build-history/0.9.4.183.*`, `build-history/G2-exact-sparse-gate-review.*` |
| adaptive video decode AUTO (0.9.4.184) | **PASS** (단일 cold 실행; 5회 통계 없음) — RTX 3080 Ti probe HW 선택, 내장/저성능 GPU 실기 검증 대기 | `build-history/0.9.4.184.*` |
| per-type adaptive decode buckets (0.9.4.185) | **PASS** (단일 cold 실행; 속도 향상 주장 없음) — 워커 시작 전 격리 3회 probe, 실제 타입별 사용 기록; tiny-only 정책 없음; 내장/저성능 GPU 검증 보류 | `build-history/0.9.4.185.*` |
| G2 exact sparse 4K H.264/HEVC/AV1 증명 (0.9.4.187) | **PROOF COMPLETE** — 실행기 HW/SW 100% 패리티; H.264 후보 지문 동일; HEVC/AV1 명시적 fallback telemetry; 기존 219/1,000 필드 동일; post-.193 Gate/정책 검토 완료·승격 없음: HEVC/AV1 gate와 기본 RefuseAll/sequential 유지, 후보 검증 opt-in 전용 | `build-history/0.9.4.187.*`, `build-history/G2-exact-sparse-gate-review.*` |
| `exactnessVerified` 필수조건 (F-1) | `CONDITIONAL` | `implementation-briefs/F-random-access-safety.*` |
| XMP Orientation Fallback | `CONDITIONAL` | `build-history/0.9.4.45.*`, `implementation-briefs/I-xmp-orientation-fallback.*` |
| 제품 acceptance (Search/Index/Comparison) | **ACCEPTED (2026-10-18 실기 보고, 18/18)** — 과거 `NOT ACCEPTED` → 0.9.4.46 결함 수정 → 실기 항목 해소 | `build-history/0.9.4.46.*`, `worklog/0.9.4.*` acceptance audit 항목 |
| GUI Stop 무응답 | **수정 완료 (0.9.4.48, 엔진 레벨)** | `build-history/0.9.4.48.*`. 실제 GUI 버튼 클릭은 NOT_VALIDATED |
| `color_thumb` no-FFmpeg classification | R1 완료(0.9.4.113) — 현행 유지 확정(사용자 확인) | `implementation-briefs/I-color-thumb-no-ffmpeg-classification.*`, `build-history/0.9.4.113.*` |
| nvcc 경고 release gate 등록 | 미결정 | `worklog/0.9.4.*` |
| 콘솔 출력 전용 회귀 테스트 | 미추가 | `worklog/0.9.4.*` |
| V — Video Content Matching | **PROPOSED / DEFERRED** — GUI 동영상 탭(자동 권장/사용자 지정), 숏폼·롱폼 관찰 간격과 프레임 예산까지 사전 설계; 0.9.4.156에서 초기 부분 Video 탭 구현(숏폼 간격, kept soft target, 정책별 캐시 분리, INI 왕복), 장편 국소 창 세분화·불확실 보강/부분 클립 실행·V5 검증 Gate는 대기. V3 구간기반 선택은 0.9.4.168에서 production 기본값 채택(legacy는 MSF_VIDEO_KEPT=legacy 롤백, 선택방식 캐시 식별 +seg/+var로 1회 재구축); V2 구조 프로브는 진단 유지(차선: 구조-윈도우 선택의 재사용 진입점, video_structure.h에 보존 사유 명시); V4 커버리지는 진단 유지(strict 임계값 미검증), Active Build Queue 밖 | development-roadmap.{ko,en}.md, implementation-briefs/V-video-content-matching.*, architecture/video-similarity-search.* |

## 버전 불변 확인

`kEngineVersion 1.5.2` · `kDatabaseVersion 1.0.6` · `kBenchmarkSchemaVersion 9` ·
`kCacheFormatVersion 11`. 0.9.4.82에서 `kEngineVersion`을 1.5.0→1.5.1로 상향(EXIF 회전 이미지 fingerprint가 최대 ±1 LSB 바뀌어 저장 쌍 재검증). DB/schema/cache 불변. 0.9.4.167에서 start_time 기준 정규화로 offset 파일 지문이 바뀜므로 engine 1.5.1→1.5.2 / cache 10→11(쌍재검증 + 캐시 1회 재구축).






