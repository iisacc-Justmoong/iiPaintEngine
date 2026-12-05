# 선택·래스터 편집·변형 객체 계약

이 API는 애플리케이션이 소유한 비트맵, 선택 및 세션 값을 입력받아 독립된 결과를 반환한다. 입력 픽셀, 파일, 이력, 전역 상태는 변경하지 않는다. 호출자가 실행 순서, 원자적 적용, Undo/Redo와 동시 접근을 관리한다. 각 실행 객체는 `execute` 진입점 하나를 제공한다. 결과의 소유 버퍼는 호출자가 관리하며 동일 실행 객체의 호출은 공유 가변 상태가 없다.

## 공통 데이터와 실패

`RasterImageData`는 절대 픽셀 좌표의 반열린 사각형과 행 우선 straight ARGB32를 소유한다. `RasterSelectionData`는 같은 좌표 체계의 0..255 커버리지다. 사각형 밖의 표본은 투명 또는 선택 0이다. 이 두 데이터의 버퍼는 크기와 정확히 일치해야 하며 양수 크기, 최대 변 16384, 최대 64 Mi 픽셀 및 표현 가능한 최종 좌표를 요구한다. 기존 `SelectionState`를 스냅샷으로 평가할 때는 기존 평가 규칙에 따라 부족한 마스크 저장 공간을 0으로 취급한다. 검증 실패는 `RasterOperationError`로 반환하고 입력을 보존한다. 할당 실패는 표준 예외로 전파한다.

`RasterEditPatchData`의 `before`와 `after`는 같은 좌표 영역의 독립 복사본이다. 결과를 실제 문서에 적용하거나 `RasterEditHistory`의 plane ID, Reader와 원자적 Writer에 연결하는 일은 호출자 책임이다. 이 값 자체가 Undo 기록이나 저장을 실행하지 않는다.

## 선택

- `RasterSelectionSnapshot`은 호출자가 정한 유한 영역에서 기존 `SelectionState`를 평가해 feather와 반전을 한 번만 반영한 바이트 마스크를 만든다. 비활성 선택은 전체 255다.
- `SelectionRefinementSession`은 Begin, Update, Commit, Cancel을 명시적 상태 값에 적용한다. Begin의 원본은 이후 Update의 영향을 받지 않고 Cancel은 원본을 반환한다. 중복 Begin, 비활성 Update/Commit/Cancel, 무효 후보는 거부한다.
- `SelectionMorphology`는 사각형 Chebyshev 이웃의 최대값으로 확장, 최소값으로 축소한다. 영역 밖은 0이며 Border는 원본에서 축소값을 뺀 안쪽 경계다. 반경 0은 확장/축소에 항등, 경계에 0을 반환한다.
- `ContiguousSelectionGrower`는 시작 픽셀을 기준으로 각 RGBA 채널의 최대 절대 차이가 허용치 이하인 연결 영역을 선택한다. 4방향이 기본이며 8방향을 선택할 수 있다. 이웃 간 연쇄 비교를 하지 않는다.
- `SimilarColorSelector`는 같은 색상 차이를 사용하지만 연결 여부와 관계없이 전체 이미지에서 선택한다.
- `SelectionColorExpansion`은 동일한 경계의 래스터와 기존 선택을 입력받고, 커버리지가 0보다 큰 기존 픽셀의 색상을 고정 참조 집합으로 사용한다. 모든 RGBA 채널의 최대 절대 차이가 0..1 허용치 이내인 픽셀을 대상으로 한다. 호출자는 straight 또는 alpha를 곱한 RGB 비교를 선택한다. 후자는 완전 투명 픽셀의 숨은 RGB를 무시하며 alpha 자체는 별도로 비교하므로 iiSharedCanvas Magic Wand의 표본 기준과 일치한다. Contiguous는 기존 선택에서 4방향 또는 8방향으로 이어지는 부분만 추가하고 Similar는 연결 여부와 관계없이 추가한다. 기존의 부분 선택 커버리지는 보존하고 새 픽셀의 커버리지는 255이다. 빈 선택·잘못된 입력·호출자가 정한 색상 수 및 색상 버킷 조회·비교 예산 초과는 입력을 변경하지 않고 오류를 반환한다. 전체 영역에 이미 선택이 있으면 색상 예산을 사용하지 않는다. C++·C·Python에서 사용할 수 있다. 이 계약은 Photoshop의 선택 색상 범위와 연결 여부에 대한 공개 설명을 참고한 독립 구현이며 동일한 픽셀 결과가 검증됐다는 뜻은 아니다. [Adobe 선택 영역 확장](https://helpx.adobe.com/photoshop/desktop/make-selections/refine-modify-selections/expand-or-contract-selection.html)
- `SelectionTransformSession`은 불변 원본 선택과 명시적 변형·출력 영역에서 미리보기 선택을 생성한다. 호출자가 원본을 보관하여 수락·취소한다.

## 픽셀 편집

- `SelectionClearPatch`는 선택 커버리지에 비례해 원본 alpha를 줄이고 숨은 RGB를 보존한다.
- `SelectionCutPatch`는 같은 지우기 결과와 선택 커버리지를 곱한 독립 클립보드 픽셀을 반환한다. 부분 알파 조각을 SourceOver로 다시 얹으면 일반적으로 원본과 같지 않을 수 있다.
- `PastePlacementPlan`은 클립보드의 절대 원점과 대상 원점으로 정한 이동, 대상에 대한 자르기, 불투명도 및 straight ARGB SourceOver를 평가한다.
- `MaskedFillEvaluator`는 선택 커버리지와 불투명도를 곱하여 기존 SourceOver 규칙으로 채운 결과를 반환한다.
- `SelectionBoundaryStroker`는 선택의 안쪽 morphology 경계에 SourceOver를 적용한다. 너비는 정수 픽셀 반경이다.
- `RasterEditFade`는 동일 영역의 before와 after를 premultiplied-alpha 색 공간에서 선형 보간한다. 0과 1은 원래 바이트를 그대로 반환한다.

## 변형과 브러시

`RasterTransformMapping`은 원본에서 대상으로 향하는 affine/projective 3×3 행렬 또는 정규 격자 메시를 표현한다. 행렬과 메시는 픽셀의 바깥 경계 좌표를 사용하고 픽셀 중심을 역방향 샘플링한다. 메시의 원본 격자는 이미지 경계에 균일하게 분포하며 각 셀은 같은 대각선으로 두 삼각형으로 나뉜다. 퇴화한 삼각형과 유효하지 않은 행렬을 거부한다. 겹치는 메시 면이 있으면 순서상 첫 삼각형을 사용한다. Nearest 및 premultiplied-alpha Bilinear 보간을 제공한다. 출력 영역은 호출자가 지정하며 범위 밖의 원본은 투명이다.

- `FreeTransformSession`은 원본 및 현재 변형을 명시적인 Begin/Update/Commit/Cancel 상태로 관리한다. 상태와 변형 데이터는 호출자가 소유한다.
- `RasterTransformPreview`는 원본을 변경하지 않고 지정된 출력 영역을 렌더링한다.
- `RasterTransformCommit`은 호출자가 제공한 미리보기와 선택을 사용하여 대상의 선택 영역을 선택적으로 지운 뒤 SourceOver로 합성한 before/after 패치를 생성한다. 불투명도는 미리보기 합성에만 적용하므로 0이어도 지정된 원본 선택은 지워진다. 실제 쓰기는 호출자가 수행한다.
- `BrushPresetCapture`는 현재 프리셋 전체를 복사하고 선택적으로 캔버스 영역을 팁 마스크로 바꾼다. 팁 추출은 alpha 또는 alpha에 반전 명도를 곱한 값을 선택한다. 기존 tip sequence가 새 팁을 가리지 않도록 추출 시 sequence를 비운다. 추출 결과는 기존 브러시 검증을 통과해야 하므로 각 변은 최대 4096픽셀, 다른 마스크를 포함한 총량은 최대 16 MiB이다. 설정만 복사할 때는 입력을 그대로 보존하므로 유효한 프리셋을 넘겨야 한다. 프리셋 식별자와 이름은 입력에 그대로 따른다.

이 기능의 C++ 및 Python 노출과 검증 범위는 구현 및 자동화 테스트와 함께 갱신한다.

## 사용과 적용 경계

C++에서는 `<iiPaintEngine>`을 포함하고 각 객체의 `execute` 결과를 확인한다. 예를 들어 `MaskedFillEvaluator{}.execute(image, selection, 0xFFFF0000U, 0.5)`는 수정된 문서가 아니라 `RasterEditPatchData`를 반환한다. 이력에 기록하려면 호출자가 현재 픽셀이 `before`와 일치하는지 확인한 뒤 `after.argb`의 바이트를 `RasterHistoryPatch`로 전달하고, 자신이 제공하는 Reader와 원자적 Writer를 `RasterEditHistory`에 연결한다. 원본 변경, 파일 저장, Undo 명령 생성은 자동으로 일어나지 않는다.

Python의 `RasterImage`, `RasterSelection`, `RasterEditPatch`는 독립적인 불변 값이다. 예를 들어 다음 코드는 입력을 보존한 채 패치를 준비한다.

```python
from iipaintengine import RasterImage, RasterSelection, MaskedFillEvaluator

image = RasterImage((0, 0, 2, 1), (0xFF000000, 0xFF000000))
selection = RasterSelection((0, 0, 2, 1), (128, 255))
patch = MaskedFillEvaluator().execute(image, selection, 0xFFFF0000)
assert patch.after.pixels == (0xFF800000, 0xFFFF0000)
```

Python 연산은 `iiPaintEngine::C`의 `iip_raster_execute`를 통해 같은 C++ 구현을 호출한다. C 호출은 입력 뷰를 호출 중에만 빌리며, 반환된 버퍼는 `iip_raster_result_free`로 해제한다. 실패 시 결과는 비어 있고 오류 코드와 진단이 반환된다. Python의 `EngineError`는 이 코드를 전달한다.

메시는 각 변의 제어점이 2..65개이고 출력 픽셀 수와 삼각형 수의 곱이 134,217,728을 초과하면 `BudgetExceeded`로 거부한다. 중첩된 메시 면은 처음 나오는 면이 우선하므로 비접힘 변형을 원하면 호출자가 제어점을 검사해야 한다. 변환 후의 픽셀이 기존 대상에 들어갈 영역도 호출자가 정한다. 반경이 큰 기존 마스크 feather를 스냅샷에서 평가하면 커널과 마스크 교집합을 픽셀마다 순회하므로 대형 이미지에서는 호출자가 작업량을 제한해야 한다. 패치와 Python 변환은 전체 지정 영역을 복사하므로 대형 영역의 임시 메모리 사용량은 이미지 크기에 비례한다.

브러시 팁의 반전 명도는 인코딩된 RGB에 Rec.709 가중치 0.2126, 0.7152, 0.0722를 적용한 뒤 `alpha × (1 - 명도)`로 계산한다. 입력 RGB는 색 공간 변환을 하지 않는다. 모든 편집 불투명도와 fade 양은 유한한 0..1 값이어야 한다. 매개변수 오류, 비활성 세션 전이, 특이 행렬·퇴화 메시, 예산 초과는 입력을 변경하지 않는다.

중앙 테두리와 중앙값 선택 연산은 명시적 픽셀·작업·임시 메모리 예산을 사용하는 독립 C++ 객체와 `iip_selection_neighborhood_execute` C ABI 및 Python API로 제공한다. 메모리 할당 실패는 `AllocationFailure`로 구별한다. 픽셀 계약과 기존 안쪽 테두리와의 차이는 [선택 마스크 계약](SELECTION_BORDER_SMOOTH.md)을 따른다.
