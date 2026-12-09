# iiPaintEngine 개발 계약

iiPaintEngine은 C++23 비트맵 파일 페인팅 라이브러리이다. 공개 API는 표준 라이브러리만 사용하며, 내부 이미지 코덱은 MIT 라이선스 stb를 고정 커밋으로 포함하여 C++23 번역 단위에서 컴파일한다. Qt, QML, LVRS, iiFileProvider, 다른 언어의 제품 소스 및 상업용 프레임워크 의존성을 추가하지 않는다.

## 비트맵과 입력

입력은 `PointerEvent → 현재 StrokePoint → RasterDabStream → BrushDab → RasterSample → StrokeCompositeBuffer → RasterLayer` 순서로 즉시 픽셀화한다. InputStrokeBuilder는 활성 여부만, RasterDabStream은 직전 점 하나와 거리·시간·방향·난수·스칼라 상태만 가진다. 좌표 목록, 전체 궤적, 벡터·텍스트 레이어, 미래 위치, 입력 replay는 생성하지 않는다. 외부 텍스트·SVG·도형은 엔진 진입 전에 픽셀로 변환한다.

BitmapPaintSession은 BitmapFile, 선택 브러시, pending/preview 픽셀, dirty rect 픽셀 이력을 소유한다. 활성 획은 시작 설정을 사용한다. release는 preview와 같은 픽셀을 확정하고 cancel은 pending 픽셀을 폐기한다. undo/redo는 픽셀 patch를 교환한다. 미리보기는 새 dab의 sample pixel만 갱신한다. 인과적 smoothing은 현재 점과 직전 filtered 점 하나만 사용한다. 마모와 획 색상은 스칼라 상태이다.

앱은 화면, 입력 수집, 좌표 변환, 시계와 이벤트 정책을 담당한다. 시간 분사는 앱이 advanceTime에 단조 증가하는 초를 전달하여 처리한다. 엔진은 타이머나 입력 좌표 queue를 소유하지 않는다. 파일 교체·clear·undo/redo·취소는 미완성 입력을 정리한다. BitmapFile은 실제 파일 경로, 감지 형식, ARGB32 픽셀, 수정 상태를 소유한다.

파일 읽기·게시는 호출자가 제공한 `BitmapFileIO` 계약을 사용한다. 엔진은 다른 SDK를
찾거나 링크하지 않으며, 파일 제공자의 원자적 저장·프리뷰 조합은 별도의
`Example/FileProvider` 소비자가 담당한다. 제공자가 없거나 실패하면 이전 편집 상태를 보존한다.

## 모듈과 의존성

`iiPaintEngine::BrushTools`는 전체 획 작성의 선택 구성요소이다. 일시적인 입력 표본을
상위 작성 계층에서 다루며, 기본 스트리밍 엔진·문서가 경로를 보관하거나 구성요소를
참조하지 않는다. 이전 `iiBrushTools` CMake 이름은 설치 호환 별칭으로 유지한다.

Application은 BitmapFile/Input/Document/Layer/Brush/Stroke/Render/History 및 기타 작업 모듈을 조합한다. 하위 모듈은 Application을 참조하지 않는다. Core는 표준 타입만 사용한다. Brush는 Stroke를 참조하지 않는다. Input은 현재 StrokePoint 하나를 방출한다. Document의 내용은 Layer/DrawingSurface 픽셀이다. Render cache는 픽셀 tile과 stamp atlas만 가진다. 순환 의존성과 상향 참조를 금한다.

프리셋 버전 3의 확장 옵션과 버전 1/2 읽기를 유지한다. 문서 버전 3은 픽셀·메타데이터·마스크·브러시·asset·raster history를 저장하고 호환 가능한 버전 2 단일 표면을 이관한다. presetV2라는 역사적 필드명 안의 formatVersion이 실제 프리셋 버전을 결정한다. 무효·미래 버전은 거부한다. 옵션 계약은 docs/BRUSH_OPTIONS.md, API 이관 계약은 docs/CXX23_MIGRATION.md에 따른다.

## 변경과 검증

모든 소스 변경에는 문서와 테스트 갱신이 따른다. 빌드 디렉터리는 build/이다. 변경 뒤 전체 빌드와 CTest를 수행한다. 예제와 테스트도 C++23으로 빌드하며 다른 언어의 실행 스크립트를 제품에 포함하지 않는다. CMake는 빌드 메타데이터이다. 미래 요구를 예측한 추상화·입력 replay 모델을 추가하지 않는다.

NativeDependencyContract와 DependencyBoundary는 언어·프레임워크·계층 경계를 고정한다. NativeBitmapContract는 형식 탐지·왕복·실패 보존을, BitmapPaintSessionContract와 PreviewPixelContract는 즉시 미리보기·확정·취소·이력·시간 분사를 검증한다. 기존 brush/input/document/layer 계약을 유지하고, InstallUpgradeContract는 삭제된 헤더를 제거한 설치본을 별도 C++23 소비자가 링크하여 실행하는지 검증한다.

공개 API나 구조체 배치 변경 시 소비자를 재빌드한다. 소스 빌드·설치·실행 증거를 구별하고 실제 펜 및 다른 플랫폼 검증 여부를 명시한다. 기존 작업과 사용자 데이터를 보존한다.

## 라이선스

이 저장소의 iiPaintEngine 모듈은 Apache License 2.0이다. 자사 소스, 문서, 도구, 테스트가 포함된다. 저작권 표시는 `Copyright (c) 2026 iisacc`이고 고지는 루트 `NOTICE`에 있다. 사람용 한국어 설명은 [docs/License.md](docs/License.md)이다.

제3자와 벤더 코드는 원래 라이선스를 유지한다. 포함한 stb 이미지 코덱은 MIT 라이선스이다. 문서 재편 중에도 그 라이선스와 외부 원본은 보존한다.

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
수정: Codex (GPT-6) · 2026-12-10 02:17 KST · 병합 충돌과 라이선스 범위 정리

## 작성·변경 기록

- 변경: Codex | 2026-12-10T02:17:52+09:00 | 병합 충돌과 라이선스 문서 동기화.
