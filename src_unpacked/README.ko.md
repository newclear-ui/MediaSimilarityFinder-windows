# MediaSimilarityFinder

## 현재 개발 버전: **0.9.4.206** (엔진 1.5.2, DB 1.0.6, 캐시 11, benchmark schema 9, CPU 146/146·GPU 147/147 CTest, 공식 기준선 0.9.2.32, v0.9.4.206은 사진 보기 크기 3단계(보통 64/크게 128/아주 크게 200)와 아이콘 폭을 따르는 그룹 설명을 추가(아주 크게 256→200, QHD에서 한 줄 3개, `view_mode_probe` 333 checks, `ui_settings_test --tr-keys` 167), TemporalAnchorV3는 실험 opt-in·기본값 LegacyV3, 기본 Modern UI·설정에서 Classic 선택 유지, G2 exact sparse 4K H.264/HEVC/AV1 패리티/fallback 증명 기록·기본값은 Gate 검토 전까지 RefuseAll/sequential 유지, G2 테스트 PATH 인코더 capability 탐색, 남은 dataset/validation 스크립트 휴지통 안전 제거·`D:\Temp\OpenCodeWork` 사용, 빌드 스크립트는 알려진 z-applocal MSB3075 병렬 실패 시 `--parallel 1` 1회 재시도, 테스트 픽스처 ffmpeg 호출은 `tests/test_support.h`의 captureSilent 사용, 테스트 임시 경로·정리는 경로 가드가 있는 `testWorkRoot`/`removeTestPath` 헬퍼 사용(`D:\Temp\OpenCodeWork` 우선), Modern QSS/팔레트/선택 스타일 헬퍼를 `gui/theme.h`로 분리, MSVC `/W4` 프로젝트 경고 0, G2 4K 테스트에 거부·취소·EOF 초과 경계 검증 추가, v0.9.4.205는 Modern 탐색기/파일 목록 텍스트 색 수정(밝은/다크 테마별 팔레트 QSS 명시) 및 네이티브 제목 표시줄·대화상자 DWM 테마 적용(Classic 기본값 복원; `ui_usability_test` 107 checks), v0.9.4.204는 Modern 전용 색상 테마 8종(Indigo 기본, Windows 강조색 실시간 동기화 System Sync, Midnight Dark, Tangerine, Emerald, Chili, GitHub Dark, VS Purple; Classic 불변; `ui_usability_test` 105 checks, `ui_settings_test --tr-keys` 168 keys), v0.9.4.203은 이미지·동영상 중복 검색용 크기 적응형 하이브리드 아이콘(`ui_usability_test` 91 checks), v0.9.4.202는 작업 관리자·탐색기·창·트레이의 앱/백엔드 아이콘을 통일(`ui_usability_test` 89 checks), v0.9.4.201은 깨진 이미지·동영상 복구 옵션(기본 ON)과 비차단 추천 창, 앱 아이콘 트레이 교체, 아이콘 콘셉트 검토를 추가(`ui_usability_test` 87 checks), v0.9.4.200은 Modern UI 2차(플랫 벡터 아이콘 세트, 앱/백엔드 아이콘 갱신, 툴바 그룹화/간격, 테두리 전용 포커스, 명확한 Monitor/Test ON 상태, 테두리형 Search Log; Classic 유지; `ui_usability_test` 73 checks), v0.9.4.199는 Modern UI 1단계 접근성 개선(의미 토큰, 읽기 쉬운 tonal 비활성 선택, 키보드 포커스 상태, 아이콘 전용 컨트롤 접근성 이름, 표 형식 숫자; `ui_usability_test` 51 checks), v0.9.4.198은 `IconGridDelegate`로 그룹 그리드 셀을 뷰 요청 아이콘 크기로 유지해 리스트 → 큰 아이콘 / 아주 큰 아이콘 전환 후 항목 겹침을 수정(`view_mode_probe` 326 checks), v0.9.4.197은 상세 로그 리포트에 강제 복구(부분 지문) 파일 목록을 표시). 전체 이력: `docs/build-history/`·`docs/version-index.md`, 현재 상태: `docs/state/current.ko.md`.

> 세션 시작: [`docs/llms.txt`](docs/llms.txt) → [`docs/state/current.ko.md`](docs/state/current.ko.md) · 에이전트 규칙: [`../AGENTS.md`](../AGENTS.md), [`AGENTS.md`](AGENTS.md)

Windows 11 x64 미디어 중복/유사 검색 엔진. CPU + GPU 공동 실행 구조로 개발 중이며 현재 concrete GPU backend는 NVIDIA CUDA입니다.

### 현재 기능
- 프로그램 소유 Index 저장소를 쓰는 증분 SQLite 인덱스.
- 이미지/비디오 지문 및 CandidateIndex 가속.
- 고속 CPU pHash(캐시된 코사인 테이블, 분리형 DCT, 1회 DCT로 normal+mirror 동시 산출)와 NVIDIA CUDA 백엔드 및 CPU 폴백. CUDA 커널이 동일한 1e-7 근사 0 스냅을 적용해 CPU와 GPU가 비트 단위로 일치.
- 전경 작업 보호 기능이 있는 상주 실시간 폴더 모니터.
- 좌우 반전 이미지/비디오 유사도 검출.
- 영속 비디오 지문 캐시(v11: 기본 프레임 + 프레임별 crop 해시, 정책별 분리 저장, 64항목 메모리 LRU).
- 중앙 crop(4:3, 1:1, 9:16) 변환 대응 2차 매칭(미러 변형 포함)과 SSIM 그레이존 검증.
- 병렬 검증, 다이아딕 샘플링 격자, 비교 시 격자 솎기를 적용한 비디오 temporal 2차 crop 비교.
- 일반 D<=8 구간의 4분할 16비트 multi-index + 반경 2 열거를 쓰는 대용량 exact CandidateIndex 가속.
- 스트리밍 매치 전달(전체 결과 유지 선택, 리포트 측 매치 수 상한 설정 가능).
- 검색 벤치마크 로그: 단계별 시간, 파일별 디코드/해시 비용, 재생분당·GB당 비디오 시간, 250ms CPU/메모리/GPU 듀티 샘플링을 완료·중단 시 단일 JSON으로 저장하고 요약 팝업 표시.
- 포터블 Windows 배포: 실행 파일 옆에 Qt 플랫폼 플러그인, FFmpeg 도구, 대응 VC++ 런타임 동봉.
- 탐색기에서 보기: 이미 열린 폴더 창을 우선 재사용하고 없으면 새로 열기. 그룹 기준 파일은 최고 유사도 우선, 동률은 해상도→용량 순.
- 현대적 Modern UI(기본)와 기존 Classic UI를 설정 > 일반에서 즉시 전환·유지(기존 위젯/동작/레이아웃 계약 보존).
- Exact sparse 4K H.264·HEVC·AV1 패리티/fallback 검증(`video_sparse_4k_test`): 생성 4K 클립의 실행기 픽셀·timestamp 100% 일치, H.264 후보 모드 지문 동일, HEVC/AV1 명시적 fallback telemetry, 기존 219·1,000 세트 지문 필드 완전 동일. 기본 정책은 `ExactnessPolicy::RefuseAll`/sequential 유지(Gate 검토 전).

### CPU + GPU 공동 실행 원칙

MediaSimilarityFinder는 CPU와 GPU를 함께 활용하는 프로그램이며, GPU가 있는 시스템이라고 해서 GPU만 사용하는 구조가 아니다. CPU는 항상 안정적인 기준/폴백 경로로 유지하고, GPU는 가능한 작업을 가속한다.

승인된 목표 자원관리 구조는 다음과 같다.

- Resource Mode: Maximum / High / Balanced / Minimum (0.9.4.96부터 Gaming→Minimum 개명, Custom 삭제).
- Maximum/High/Balanced/Minimum은 CPU 자원 정책을 결정한다 (Minimum 25/25, 사용자 직접 지정은 GUI에서 제거, 정책 계층은 유지).
- GPU는 ON/OFF만 사용한다 (설정 일반 탭의 GPU 가속 스위치).
- GPU ON 상태에서는 GPU 사용률을 사용자가 직접 지정하지 않고 Adaptive GPU Scheduler가 자동으로 작업량을 결정한다.
- CPU/GPU 작업 배분은 50:50으로 고정하지 않고 실제 처리능력, 현재 시스템 부하, queue 상태, 데이터 이동 비용을 반영해 동적으로 조정한다.
- 다른 프로그램이 CPU/GPU를 사용하면 MediaSimilarityFinder도 실시간 상태를 반영하여 작업량을 줄이거나 늘린다.
- 최초 실행/교정 시 측정한 하드웨어 성능 프로파일은 INI에 저장하여 다음 검색의 초기값으로 사용하되, 현재 실행의 실시간 부하가 우선한다.
- 저사양 GPU 또는 GPU 가속이 불리한 환경에서는 CPU 중심 또는 CPU-only 실행으로 자동 수렴할 수 있어야 한다.
- GPU video decode/NVDEC 역시 선택적 backend로 취급하고, 실패 시 Software FFmpeg 경로로 안전하게 폴백한다.

세부 설계와 구현 순서는 [CPU/GPU Adaptive Resource Scheduling](docs/architecture/resource-scheduling.ko.md) 및 [GPU Backend and Build Naming Roadmap](docs/architecture/gpu-backend-roadmap.ko.md)에 기록한다.

> 참고: 0.9.4.0은 Node A 기반(GPU 용어/추상화, GPU ON/OFF UI, 빌드 명명, 벤치마크 계측)을 구현했다. 내부 GPU cap은 Node B Adaptive Scheduler가 대체할 때까지 deprecated 상태로 유지하며, INI 성능 프로파일은 Node C에서 온다.

### 개발 넘버링
- 0.9.1.x: CPU 베이스라인
- 0.9.2.x: GPU 및 고급 검색 개발
- 0.9.3.x: 벤치마크·패키징·정확도 후속
- 0.9.4.x: Node A → B → C → D → I 분석/계측까지의 현재 개발선
- 1.0.0: CPU + GPU 완성 목표

빌드 기록은 docs/build-history/에 한글/영문으로 관리하며 현재 0.9.4.44 기준 CTest는 GPU 101개 / CPU 100개입니다. 아키텍처 문서는 docs/architecture/ 참조.


### Benchmark / Telemetry 방향

0.9.4.x에서는 Adaptive Scheduler와 함께 benchmark도 전면 개편한다. 총 시간뿐 아니라 CPU/GPU/decoder throughput, scheduler 판단, calibration, backend 선택, fallback, queue/transfer, video decode 병목을 기록하며, 측정되지 않은 값은 0으로 기록하지 않는다.

자세한 내용은 [Benchmark and Runtime Telemetry Roadmap](docs/architecture/benchmark-telemetry-roadmap.ko.md)을 참조한다.
