# iiPaintEngine 개발 계약

iiPaintEngine은 C++23 비트맵 파일 페인팅 라이브러리이다. C++ 공개 API는 표준 라이브러리만 사용하며, 내부 이미지 코덱은 MIT 라이선스 stb를 고정 커밋으로 포함하여 C++23 번역 단위에서 컴파일한다. Python 표준 라이브러리로 별도 C ABI를 호출하는 선택형 비트맵 API를 제공한다. Qt, QML, LVRS, iiFileProvider 및 상업용 프레임워크 의존성을 추가하지 않는다.

## 비트맵과 입력

입력은 `PointerEvent → 현재 StrokePoint → RasterDabStream → BrushDab → RasterSample → StrokeCompositeBuffer → RasterLayer` 순서로 즉시 픽셀화한다. InputStrokeBuilder는 활성 여부만, RasterDabStream은 직전 점 하나와 거리·시간·방향·난수·스칼라 상태만 가진다. 좌표 목록, 전체 궤적, 벡터·텍스트 레이어, 미래 위치, 입력 replay는 생성하지 않는다. 외부 텍스트·SVG·도형은 엔진 진입 전에 픽셀로 변환한다.

BitmapPaintSession은 BitmapFile, 선택 브러시, 획 시작 픽셀, 누적 버퍼와 dirty rect 픽셀 이력을 소유한다. 수락한 각 입력은 실제 BitmapFile 픽셀에 즉시 쓰며 previewPixels()는 같은 픽셀을 가리킨다. 활성 획은 시작 설정을 사용한다. 변경된 release는 Undo 델타를 기록하고 기본 쓰기 설정으로 전체 파일을 자동 저장한다. 저장 실패는 committed=true와 IoFailure를 반환하며 편집과 이력을 보존한다. cancel은 획 시작 픽셀을 복원하고 undo/redo는 픽셀 patch를 교환한다. 획 중 명시적 저장은 현재 픽셀을 저장한다. undo/redo/clear 자체는 자동 저장하지 않는다. 인과적 smoothing은 현재 점과 직전 filtered 점 하나만 사용한다. 마모와 획 색상은 스칼라 상태이다.

앱은 화면, 입력 수집, 좌표 변환, 시계와 이벤트 정책을 담당한다. 시간 분사는 앱이 advanceTime에 단조 증가하는 초를 전달하여 처리한다. 엔진은 타이머나 입력 좌표 queue를 소유하지 않는다. 파일 교체·clear·undo/redo·취소는 미완성 입력을 정리한다. BitmapFile은 실제 파일 경로, 감지 형식, ARGB32 픽셀, 수정 상태를 소유한다.

파일 읽기·게시는 호출자가 제공한 `BitmapFileIO` 계약을 사용한다. 엔진은 다른 SDK를
찾거나 링크하지 않으며, 파일 제공자의 원자적 저장·프리뷰 조합은 별도의
`Example/FileProvider` 소비자가 담당한다. 제공자가 없거나 실패하면 이전 편집 상태를 보존한다.

## 모듈과 의존성

`iiPaintEngine::BrushTools`는 전체 획 작성의 선택 구성요소이다. 일시적인 입력 표본을
상위 작성 계층에서 다루며, 기본 스트리밍 엔진·문서가 경로를 보관하거나 구성요소를
참조하지 않는다. 이전 `iiBrushTools` CMake 이름은 설치 호환 별칭으로 유지한다.

Application은 BitmapFile/Input/Document/Layer/Brush/Stroke/Render/History 및 기타 작업 모듈을 조합한다. 하위 모듈은 Application을 참조하지 않는다. Core는 표준 타입만 사용한다. Brush는 Stroke를 참조하지 않는다. Input은 현재 StrokePoint 하나를 방출한다. Document의 내용은 Layer/DrawingSurface 픽셀이다. Render cache는 픽셀 tile과 stamp atlas만 가진다. 순환 의존성과 상향 참조를 금한다.

`iiPaintEngine::C`와 Python API는 Application 바깥의 선택형 어댑터이다. C++ 엔진은 이 어댑터나 Python을 참조하지 않는다. 파일 바이트는 메모리에서 주고받으며 실제 경로의 읽기와 쓰기는 호출자가 담당한다. 현재 범위와 수명·오류 계약은 docs/PAINT_ENGINE_HARDENING.md에 따른다.

선택·픽셀 편집·원근/메시 변형·프리셋 캡처는 docs/RASTER_OPERATIONS.md의 명시적 값과 비파괴 패치 계약을 따른다. C++ 및 Python 호출자는 실제 문서 쓰기와 이력 연결을 책임진다. 빌드 시 iiSDKCore의 Contracts를 참조하며 설치된 공개 헤더와 라이브러리의 소비자에게는 이 빌드 전용 참조를 전파하지 않는다.

프리셋 버전 4의 확장 옵션과 버전 1/2/3 읽기를 유지한다. 문서 버전 4는 픽셀과 바이트 배열을 길이 접두 바이너리 청크에 저장하고 버전 3 및 호환 가능한 단일 표면 문서를 읽는다. presetV2라는 역사적 필드명 안의 formatVersion이 실제 프리셋 버전을 결정한다. 무효·미래 버전은 거부한다. 옵션 계약은 docs/BRUSH_OPTIONS.md, API 이관과 바이너리 포맷 계약은 docs/CXX23_MIGRATION.md에 따른다.

## 변경과 검증

모든 소스 변경에는 문서와 테스트 갱신이 따른다. 빌드 디렉터리는 build/이다. iiSDKBuilder의 `--project-build-directory`를 사용하고 변경 뒤 전체 빌드와 CTest를 수행한다. 엔진과 C ABI는 C++23으로 빌드하며 Python 표준 라이브러리 어댑터와 해당 계약 테스트를 함께 유지한다. CMake는 빌드 메타데이터이다. 미래 요구를 예측한 추상화·입력 replay 모델을 추가하지 않는다.

`install.py`는 이미 빌드한 `build/`의 CMake 설치를 호출한다. 별도 prefix가 필요하면 `--prefix`를 지정한다.

NativeDependencyContract와 DependencyBoundary는 언어·프레임워크·계층 경계를 고정한다. NativeBitmapContract는 형식 탐지·왕복·실패 보존을, BitmapPaintSessionContract와 PreviewPixelContract는 즉시 픽셀 쓰기·자동 저장·취소·이력·시간 분사를 검증한다. 기존 brush/input/document/layer 계약을 유지하고, InstallUpgradeContract는 삭제된 헤더를 제거한 설치본을 별도 C++23 소비자가 링크하여 실행하는지 검증한다.

공개 API나 구조체 배치 변경 시 소비자를 재빌드한다. 소스 빌드·설치·실행 증거를 구별하고 실제 펜 및 다른 플랫폼 검증 여부를 명시한다. 기존 작업과 사용자 데이터를 보존한다.

<!-- workspace-docs:agent:start -->
## 문서 구조와 에이전트 탐색

- 프로젝트 루트의 `README.md`는 사람용 영문 진입 문서이며 `AGENT.md`는 에이전트 진입점이다.
- 하위 인간용 Markdown과 구조화된 agent JSON을 함께 유지한다. Markdown이 원본이며 JSON은 원문 해시와 줄 범위를 가진 파생 문서이다.
- 먼저 [docs/agent-index.json](docs/agent-index.json)에서 관련 문서와 JSON 투영을 찾는다. 원문 SHA-256이 다르면 현재 Markdown을 읽고 투영을 갱신한다.
- JSON의 규칙 후보는 검색용 어휘 일치 결과이다. 과거 기록·예제·실패 상태를 현재 지시나 검증 완료로 자동 해석하지 않는다.
- 기존 프로젝트별 규칙, 동결된 증거, 라이선스, 외부 원본, 사용자 데이터와 다른 작업의 변경을 보존한다.
- 이 문서 재편 지침은 과거 작업의 기능 구현·배포를 자동 재개하라는 요청이 아니다. 현재 사용자의 작업 범위를 우선한다.
- 문서를 수정하면 JSON 쌍·색인을 함께 갱신하고 검증한다. 기존 소스 변경에 대한 빌드·테스트 규칙은 계속 따른다.

Workspace에서 이 프로젝트의 문서를 갱신하는 명령은 다음과 같다.

```sh
python3 ../../Engineering/WorkspaceDocumentation/App/workspace_docs.py --workspace ../.. sync --project SDK/iiPaintEngine
```
<!-- workspace-docs:agent:end -->

---
작성: Codex (GPT-6) · 2026-12-14 15:06 KST · 기존 AGENTS.md 계약을 필수 에이전트 진입 문서로 복원

## 작성·변경 기록

- 작성: Codex | 2026-12-14T15:06:50+09:00 | 색인된 기존 AGENTS.md 계약을 AGENT.md 진입 문서로 복원.
