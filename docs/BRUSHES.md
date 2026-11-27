# 고급 비트맵 브러시

`BrushPreset`은 팁, 모양, 간격, 색상, 입력 반응, 재질을 소유하는 편집 가능한 값 객체이다. `resolveBrushPreset()`은 설정을 검증하고 `BrushState` 실행 스냅샷을 만든다. 실패한 결과에는 `brush`가 없으며 `errors`에 원인이 기록된다. Brush 모듈은 표준 C++23만 사용하며 Stroke 모듈을 참조하지 않는다.

```cpp
#include <iiPaintEngine>

BrushPreset preset = builtInBrushPresets().front();
preset.size = 24;
preset.shape.angleMode = BrushAngleMode::StylusRotation;
preset.shape.roundness = 0.35;

BrushDynamicsBinding pressure;
pressure.source = BrushDynamicsSource::Pressure;
pressure.target = BrushDynamicsTarget::Flow;
pressure.curve.points = {{0, 0.05}, {0.3, 0.2}, {0.75, 0.8}, {1, 1}};
preset.dynamics.bindings.push_back(pressure);

auto resolved = resolveBrushPreset(preset, 0xFF336699U, 1234);
if (!resolved.brush) { /* report resolved.errors */ return; }
RasterDabStream stream;
StrokePoint point{{100, 80}, 0.6, 0.0};
point.rotationRadians = 0.4;
auto dabs = appendRasterDabs(stream, point, *resolved.brush);
auto pixels = projectBrushDabs(dabs, resolved.brush->rasterizer, {}, resolved.brush->material);
// 픽셀을 RasterLayer / BitmapFile에 즉시 적용한다. 붓 자국을 작품 데이터로 보관하지 않는다.
```

## 설정과 단위

- 영역: 모양; 지원 설정: 원·사각·마름모의 절차적 팁, 알파 마스크 팁, 두께 비율, X/Y 반전
- 영역: 방향; 지원 설정: 기존 자동 모드, 고정, 진행 방향, 기울기 방위, 펜 축 회전 + 고정 각도
- 영역: 다중 팁; 지원 설정: 최대 256개 마스크의 순환·시드 난수·압력 구간 선택; 각 팁의 긴 변을 지정 크기에 맞춤
- 영역: 획; 지원 설정: 절대 간격 또는 크기 대비 간격, 압력 크기를 따르는 간격, flow, opacity cap, hardness, density, 시작 거리 taper
- 영역: 산포; 지원 설정: 스탬프 개수와 개수 변동, 양축·진행 방향·수직 방향, 사각·균일 원판 분포, 절대 거리 또는 브러시 크기 기준 반경
- 영역: 색상; 지원 설정: 전경/보조색 혼합, HSV 변화, 스탬프마다 또는 획마다 고정되는 색상 난수
- 영역: 재질; 지원 설정: 기존 팁·진행 방향·문서·종이 좌표 텍스처, 이중 마스크, WetPaint/Smudge/Mixer, bristle 설정
- 영역: 에어브러시; 지원 설정: 정지 상태에서도 초당 지정 횟수로 분사; 시간 기반 배치가 거리 기반 배치를 대체
- 영역: 대칭; 지원 설정: 수직·수평·두 축, 최대 64구간 방사형·만다라; 동적 상태를 유지한 현재 자국 복제
- 영역: 안정화; 지원 설정: 기존 지수 필터와 당김줄 방식, 정지 시간 기반 따라잡기, 선택적 획 끝점 완결
- 영역: ABR 입력; 지원 설정: v1/v2 팁·간격 및 v6/v7/v9/v10 샘플 팁, 8/16비트 Raw·PackBits; 현대식 전체 설정은 미복원 경고

0.5의 단위·자원 제한·호환성 경계와 사용 예는
[BRUSH_EXPANSION.md](BRUSH_EXPANSION.md)에 정리되어 있다. 새 프리셋은 형식 4이며
기존 형식 1/2/3을 읽는다. 공개 구조체가 확장되었으므로 소비자는 다시 빌드해야 한다.

좌표·크기·거리·속도는 문서 픽셀, 초, 문서 픽셀/초 단위이다. 각도는 라디안, 압력은 `[0,1]`, 기울기 X/Y와 tangential pressure는 `[-1,1]`이다. `BrushStrokeSettings::spacing > 0`이면 절대 간격이 `spacingRatio`보다 우선한다. 크기 상한은 4096이다. `shape.roundness`는 `[0.01,1]`이다.

`opacity`는 한 획의 누적 불투명도 상한이며 `flow`는 각 스탬프의 잉크량이다. 팁과 재질의 부분 마스크는 잉크량에 적용하므로 같은 획에서 여러 번 덧칠하면 가장자리도 상한까지 점진적으로 진해진다. `RasterSample::argb`의 알파는 비어 있는 획에 대한 해당 스탬프의 실제 기여량이며 `opacityCap`은 팁 마스크를 곱하기 전의 획 상한이다. 수동으로 `RasterSample`을 생성하는 소비자도 이 계약을 따른다. 별도 획은 이미 확정된 픽셀 위에 각각 합성된다. 실험 조건과 관측의 한계는 [Photoshop 브러시 관측과 누적 계약](PHOTOSHOP_BRUSH_ACCUMULATION.md)에 기록한다. 절차적 팁의 hardness는 중심의 불투명 영역과 가장자리 감쇠 폭을 바꾸며, 이미지 마스크의 hardness는 기존 알파 응답을 조절한다. 팁은 알파 마스크이다. 다색 이미지 스탬프는 지원하지 않는다.

크기와 동적 응답을 모두 곱한 최종 산포 반경은 문서 픽셀 1,000,000 이내로 제한한다. 개별 설정이 유효하더라도 곱한 결과가 정수 픽셀 좌표 범위를 넘지 않도록 하기 위함이다.

## 입력을 속성에 연결

기존 `sizeResponse`, `flowResponse` 등의 동작을 먼저 평가한 뒤 `dynamics.bindings`를 배열 순서대로 적용한다. 각 연결은 입력 범위 정규화, 반응 곡선, `Multiply`·`Add`·`Replace` 결합 방식을 가진다. 각도·색조처럼 기본값이 0인 속성을 직접 제어할 때는 `Add` 또는 `Replace`를 사용한다.

입력은 Pressure, Velocity, Tilt, TiltX, TiltY, Direction, Rotation, TangentialPressure, Distance, Time, Random, StrokeRandom, Custom이다. `Custom`은 `StrokePoint::custom[0..7]`에 전달하는 앱 정의 스칼라이다. 센서가 지원하지 않는 펜 회전·tangential pressure는 0으로 전달된다.

출력은 Size, Flow, Opacity, Hardness, Spacing, Scatter, Rotation, Roundness, TextureDepth, Wetness, DryOut, BristleSpread, ScatterCount, Hue, Saturation, Value, ColorMix, Mix이다. Hue는 한 바퀴를 1로 표현한다. 색상 출력은 `color.enabled`가 켜졌을 때 적용된다. Flow 등 scale 출력은 기반 설정에 곱해진다. ScatterCount는 기반 개수에 곱한 뒤 반올림하며 0–256으로 제한한다.

`inputMinimum`과 `inputMaximum`은 원래 입력의 단위로 지정한다. 예를 들어 `Velocity`의 0–1200, `Time`의 0–2, `Rotation`의 0–6.283을 각각 곡선의 0–1로 정규화할 수 있다. 범위 밖 입력은 끝값에 고정한다. Time은 획 시작 후 경과 시간, Distance는 시작 후 누적 거리이다.

프리셋의 각 곡선은 최대 64개의 `(input, output)` 매듭을 받는다. 입력 좌표는 `[0,1]`에서
엄격하게 증가해야 한다. 프리셋 로드와 해석은 역순·중복·비유한 매듭을 거부한다. 각 구간에는
Linear, EaseIn, EaseOut, EaseInOut을 적용한다. 매듭이 비어 있으면 `min/center/max` 세 값을
쓰고 한 개면 해당 매듭의 출력값을 사용한다.

dab 생성 이벤트는 활성 곡선을 한 번 검증한 뒤 간격, 산포, dab 속성 계산에 같은
`BrushDynamicsEvaluator`를 사용한다. 평가마다 P개 매듭의 구간을 O(log P) 이분 탐색으로
찾고 기존 보간식을 적용한다. `evaluateBrushResponseCurve`와 `resolveBrushDynamics`는 직접
편집한 입력을 단독 호출로 받을 수 있도록 호출 시 검증한다. 잘못된 매듭은
`std::invalid_argument`로 보고한다. 여러 입력을 평가할 때는 원본 설정의 수명과 불변성을
보장하는 범위에서 `BrushDynamicsEvaluator`를 재사용할 수 있다.

`BrushResponseCurveOrdering`은 64개 비균일 매듭과 네 가지 easing에서 선형 기준 구현과
보간 결과가 비트 단위로 일치하는지 검사한다. 비정렬 프리셋과 직접 편집한 설정을 거부하고, 이벤트
실패 후 원래 획 상태에서 재시도할 수 있는지도 검증한다.

최대 64개 연결을 사용한다. `pressureInputEnabled`, `velocityInputEnabled`, `tiltInputEnabled`, `randomInputEnabled`는 해당 연결에도 적용된다. 시드와 동일한 입력·설정은 동일한 결과를 낸다. 한 획에서 센서 이벤트의 순서나 시각을 변경하면 속도·시간 반응이 달라질 수 있다.

## 시간 분사와 화면 연결

core 호출자는 단조 증가하는 초 단위 time을 전달한다. 정지 분사는 같은 위치와 센서 상태를 새 시각으로 다시 전달한다. 한 이벤트에서 최대 65,536개 스탬프 또는 배치까지 허용한다. 비유한 입력, 역행 시간, 과도한 이벤트는 예외로 거부하고 기존 stream 상태를 보존한다. 생성된 팁의 기본 지름은 4096으로 제한하며 극단적인 크기·고밀도 설정은 픽셀 투영 비용이 크다.

`BitmapPaintSession::setBrushPreset()`은 C++ 객체를, `setBrushPresetData(payload)`는 직렬화된 프리셋을 적용한다. 실패하면 false와 `lastError()`를 반환하며 기존 설정을 유지한다. `brushPresetData()`는 전체 프리셋을 직렬화한다. 색상은 `setBrushColor(argb)`로 지정한다.

활성 획은 press 시점의 브러시 설정 스냅샷을 사용한다. 도중에 선택한 프리셋은 다음 획에 적용된다. 앱이 단조 증가하는 초를 `advanceTime(seconds)`에 전달하면 같은 위치에 에어브러시를 다시 분사한다. release·cancel·파일 교체·undo는 미완성 픽셀을 정리한다. 엔진에는 타이머·GUI 이벤트 루프·좌표 queue가 없다.

`builtInBrushPresets()`는 Pressure Ink, Grain Pencil, Soft Airbrush, Flat Marker, Color Spray, Wet Flat Mixer의 독립적으로 편집 가능한 예제를 반환한다. 목록의 객체를 수정해 다른 브러시를 만들 수 있다.

## 저장과 호환성

프리셋 출력 버전은 4이다. `readBrushPreset()`은 버전 1, 2, 3, 4를 읽고 오류 목록을 반환한다. `deserializeBrushPreset()`은 잘못된 입력에 `std::invalid_argument`를 던진다. 미래 버전, 잘못된 enum·숫자·마스크·곡선, 중복 키, 과도한 배열/페이로드를 거부한다. 마스크 전체는 16 MiB, 직렬화 입력은 40 MiB로 제한한다. 문자열의 개행·탭·역슬래시를 보존한다.

`snapshotBrushPreset()`과 `restoreBrushPreset()`은 모든 설정을 복사한다. 문서 버전 4의 `brushSources`는 완전한 프리셋을 `presetV2` 바이너리 청크에 넣고 이전 필드도 함께 기록한다. 문서 버전 3의 `presetV2`는 16진수로 인코딩되어 있다. 두 형식에서 프리셋 자체의 `formatVersion`이 프리셋 버전을 결정한다. 엔진은 `presetV2`를 우선하고 잘못된 프리셋이면 문서를 호환 불가 상태로 반환한다. `presetV2`가 없는 기존 문서는 이전 필드로 읽는다.

설계 범위는 [Adobe의 브러시 동적 속성](https://helpx.adobe.com/ie/photoshop/using/adding-dynamic-elements-brushes.html)과 [CLIP STUDIO의 다중 팁 설정](https://tips.clip-studio.com/en-us/articles/678)을 참고했다. 두 제품의 완전한 재현이나 ABR/SUT 호환성을 뜻하지 않는다. 기존 습식 혼색은 픽셀 샘플링 모델이며 유체 시뮬레이션이 아니다. 원본 궤적 저장, 종료점 taper, 전체 경로 smoothing, 리본 벡터는 bitmap-only 계약에 포함되지 않는다.

## 추가 브러시 옵션

0.3.0은 명시적인 Jitter/Control/Fade/Minimum, 자세 고정, 텍스처 반전·명암·깊이·혼합, 색상 순도, Noise/Wet Edges, 이중 팁 산포, 마모·분사 팁과 인과적 smoothing 옵션을 추가한다. 단위, 기본값, 계산 순서, Photoshop 자료와의 대응 및 검증 범위는 [브러시 옵션 계약](BRUSH_OPTIONS.md)에 기록하였다. 모든 새 효과는 기본값에서 비활성이며 기존 프리셋의 결과를 유지한다.

## 실행 가능한 견본

`Example/FileProvider/App/BrushGallery.cpp`는 각 입력점을 즉시 픽셀화하며 여섯 프리셋을 한 PNG로 출력한다. 파일 제공자와 엔진을 별도 소비자로 구성해야 한다. 라이브러리·공개 헤더·소비자·예제·테스트 모두 C++23을 요구한다. 공개 타입이 바뀌었으므로 SDK를 교체할 때 소비자도 재빌드해야 한다.

```sh
cmake -S Example/FileProvider -B build/file-provider-app -DCMAKE_PREFIX_PATH="/path/to/iiPaintEngine;/path/to/iiFileProvider"
cmake --build build/file-provider-app --parallel
build/file-provider-app/iiPaintEngineBrushGallery Example/FileProvider/resources/brush-gallery.png
```
