# 페인트 엔진의 안전성, 성능과 Python API

## 검토 범위와 보존할 계약

문서 아카이브, 라이브 비트맵·마스크 세션, BrushTools와 코덱은 입력의 실제 크기와
호출자 예산을 기준으로 작업한다. 부분적으로 실패한 문서 읽기와 예산을 초과한 입력은
부분 결과를 확정하지 않는다. 이 문서는 현재 소스와 자동 계약 검사의 범위를 기록한다.
기존 버전 3과 호환되는 단일 표면 문서는 계속 읽고, 문서 출력은 버전 4로 기록한다.

명시된 `formatMagic`은 `iiPaintDocument`여야 한다. 명시된 `formatVersion`은 부호 없는
10진 정수 1–4여야 하며 0, 음수, 잘린 숫자, 오버플로와 미래 버전은 거부한다.
식별자를 생략한 문서는 기본 식별자를 사용하고, 버전을 생략한 문서는 버전 1 단일
표면 형식으로 읽는다. 다른 식별자를 가진 `DocumentArchive`는 문자열과 스트림 어느
쪽으로도 기록하지 않는다.
오류는 부분 문서가 없는 `compatible = false`와 진단으로 반환한다.

문서 명령의 `HistoryStack::nextSequence`에서 `UINT64_MAX`는 식별자 소진을 뜻한다.
최댓값을 사용한 이전 이력도 열고 Undo·Redo할 수 있지만 새 명령 기록은 거부하며
기존 Undo·Redo 분기를 보존한다. `clearHistory()`는 이력을 비우고 번호를 1부터 다시
시작한다. 비트맵 세션의 픽셀 델타 이력은 이 명령 식별자를 사용하지 않는다.

## 항목별 구현과 자동 검사

- S1: 문서별 총 레이어·깊이·dirty 사각형·이력·자산 한도를 적용하고, 각 항목의 실제 키를 확인한 뒤 예약한다. `DocumentSerializerContract`가 음수, 거대 수, 누락 키와 깊이 64/65를 검사한다.
- D1: 비트맵과 마스크 이벤트는 dab 배치와 캔버스 안의 예상 픽셀 방문 수를 제한한다. `PaintSessionBudgetContract`가 10억 픽셀 거리의 거부와 진행 중 픽셀·이력 보존을 검사한다.
- B1, M1: 획 버퍼는 재사용하고 변경 사각형만 복원한다. `PaintSessionBudgetContract`와 `MaskPaintSessionContract`가 기준 픽셀, 취소와 이력을 검사한다. 비트맵의 8192×8192 선택 검사는 100개 획과 전체 픽셀, 입력 처리의 대형 할당 여부를 비교하며 자동 저장 할당은 별도로 취급한다.
- Q1: `PreviewQueue`는 새 점 구간의 수명 보장 뷰를 발행하고 렌더러는 성공한 체크포인트부터 이어간다. 테이퍼와 양방향 보정처럼 과거 결과가 달라지는 경우 종료 때 전체 획을 한 번 다시 렌더한다. `PreviewQueueAllocation`과 `PreviewQueueContract`가 100,000점의 전달과 최종 픽셀 동등성을 검사한다.
- B2: 비트맵 Undo·Redo는 바이트와 항목 수 예산을 공유하며 오래된 항목을 제거한다. 픽셀 XOR 델타는 이득이 있으면 RLE로 보관한다. `PaintSessionBudgetContract`가 이력 분기, 거부, clear와 Undo·Redo를 검사한다.
- S2, S3: 문서 인덱스는 입력의 문자열 뷰와 해시를 사용하고 숫자 변환에는 가능한 경우 charconv를 사용한다. 버전 4는 픽셀과 바이트 배열을 길이 접두 바이너리 청크에 기록한다. `DocumentSerializerPerformance`와 `DocumentArchiveMemory`가 이전 형식 호환성과 할당 피크를 검사한다.
- S4, S5: 이력 패치는 최종 벡터 슬롯에서 복원한다. 잘못된 16진수와 실제 표면 픽셀 수가 치수와 다른 입력은 거부한다. `DocumentArchiveMemory`와 `DocumentSerializerContract`가 소유권, 손상 입력과 왕복을 검사한다.
- G1, G2: 언더플로한 안정화 시상수는 보정을 생략하며 출력 좌표의 유한성을 확인한다. 스무딩과 길이 의존 테이퍼를 함께 쓰는 전체 획은 생성한 dab을 재사용한다. `BrushTools.Correction`과 `BrushTools.SmoothedTaper`가 경계값과 생성 호출 수를 검사한다.
- G3, G4: 타일 접근은 직전 타일 캐시와 해시 인덱스를 사용하며 원본 행 복사도 지원한다. 사후 보정 구간 트리는 내부 노드만 저장해 가중 중심 병합의 수치 특성을 유지한다. `GestureTileAccess`와 `GestureCorrection`이 결과와 메모리를 검사한다.
- X1, X2, X3: 마스크는 AutoMask 분기를 행 순회 밖으로 옮기고 dirty 범위를 행 단위로 합친다. feather 정규화 결과는 스레드별로 재사용한다. 반응 곡선은 정렬을 검증하고 이분 탐색한다. `MaskDabRaster`, `LocalizedBrushMemoization`, `BrushResponseCurveOrdering`이 기준 결과와 계산 범위를 검사한다.
- C1, A1: HDR 채널 변환은 256값 테이블을 재사용하며 ABR 가져오기는 반복 경고를 종류별로 묶는다. `BitmapCodecOptimization`과 `AbrBrushImportContract`가 픽셀·코덱 결과와 경고 수를 검사한다.

해시 인덱스의 선형 비용은 평균적인 해시 분포에 대한 설명이다. dirty 비용은 실제 변경
픽셀 개수가 아니라 이들을 둘러싼 사각형 면적에 비례한다. 비트맵 초기 생성은 전체
픽셀과 누적 버퍼를 확보한다. 마스크 이력은 현재 별도 바이트 예산이 없으며, 문서
읽기는 이미 호출자가 보유한 입력의 총 바이트를 제한하지 않는다. 호출자는 입력 크기와
마스크 편집 수명에 맞는 상위 정책을 적용해야 한다.

## 비트맵의 즉시 편집과 획 단위 저장

`BitmapPaintSession`은 각 포인터 이벤트의 dab과 샘플을 생성해 누적한 뒤 실제
`BitmapFile` 픽셀에 동기적으로 쓴다. `previewPixels()`는 호환성을 위해 남은 같은
픽셀의 뷰이다. 획 시작 픽셀 사본과 누적 버퍼는 획 불투명도·지우기 합성, 취소,
Undo 델타를 위해 유지한다. 젖은 브러시의 소스는 해당 시작 사본이다. 마스크 세션과
별도 BrushTools 렌더 경로는 이 비트맵 세션의 파일 자동 저장 계약에 포함되지 않는다.

변경된 Release는 한 개의 픽셀 델타를 Undo 이력에 기록한 뒤 현재 파일 전체를 기본
쓰기 옵션으로 동기식 저장한다. 변경이 없거나 취소된 획은 저장하지 않는다. Undo·Redo와
clear는 저장하지 않으므로 호출자가 명시적으로 저장할 수 있다. 획 중 `save()` 또는
`saveAs()`는 현재 픽셀을 기록한다. 저장 후 취소해 복원된 픽셀이 저장본과 다르면
수정 상태가 다시 설정된다. 이력 예산을 초과해 확정할 수 없으면 픽셀을 시작 상태로
복원하고 `BudgetExceeded`를 반환한다.

자동 저장 실패는 `accepted=false`, `committed=true`, `IoFailure`를 함께 반환한다.
이미 기록된 이력과 라이브 픽셀은 보존되며 `lastError()`를 확인한 뒤 `save()`를
재시도하거나 `saveAs()`를 선택할 수 있다. 읽기 전용 입력 형식은 `saveAs()`가 필요하다.
자동 저장은 전체 이미지 인코딩과 게시 비용을 치르므로 캔버스 크기에 따른 동기식 지연과
임시 메모리가 발생할 수 있다. JPEG 등 손실·평탄화 형식은 기본 인코더 설정을 사용하고
메타데이터를 보존하지 않는다.

설계 조사에서는 Krita의 [페인터 트랜잭션](https://github.com/KDE/krita/blob/master/libs/image/kis_painter.cc),
[페인터 기반 획 전략](https://github.com/KDE/krita/blob/master/libs/ui/tool/strokes/kis_painter_based_stroke_strategy.cpp),
[프리핸드 획 처리](https://github.com/KDE/krita/blob/master/libs/ui/tool/strokes/freehand_stroke.cpp)를
참조했다. 실제 픽셀 장치에 그리면서 획 경계에서 이력을 관리하는 개념을 독립적으로
구현했으며 Krita에도 별도 간접 페인팅 경로가 있다.

`BitmapPaintSessionContract`는 Press·Move 중 실제 픽셀과 파일 게시 시점, Release의
저장 결과, 취소·Undo·Redo를 검사한다. `BitmapSessionInputContract`는 획 중 저장과
취소, 게시 실패 후 편집·이력 보존과 재시도를 검사한다. `PreviewPixelContract`는
직접 쓰기와 기존 합성의 픽셀 일치 및 잘못된 버퍼를 검사한다.
별도 `iiPaintEngine.FileProvider` 소비자 검사는 실제 iiFileProvider를 연결하여
Release의 디스크 파일 게시와 저장된 픽셀의 재읽기를 검사한다.

## Python과 C ABI

데스크톱에서는 `IIPAINTENGINE_BUILD_PYTHON=ON`이 기본값이다. 선택형 공유 라이브러리
`iiPaintEngineC`와 `lib/python/iipaintengine.py`를 설치한다. 엔진은 Python을 링크하지
않으며 Python 어댑터는 표준 라이브러리의 `ctypes`만 사용한다. 테스트를 빌드할 때는
Python 3 인터프리터가 필요하다. iOS와 Emscripten에서는 이 옵션이 기본적으로 꺼지며
현재 Python 런타임 대상으로 지원하지 않는다.

설치 prefix의 `lib/python`을 Python 모듈 검색 경로에 추가한다. 라이브러리가 같은
prefix의 `lib` 또는 Windows `bin`에 없으면 `IIPAINTENGINE_LIBRARY`에 해당 라이브러리
전체 경로를 지정한다. C/C++ 소비자는 `find_package(iiPaintEngine CONFIG REQUIRED
COMPONENTS C)`와 `iiPaintEngine::C`, `Python/PaintEngineC.h`를 사용할 수 있다.

```python
from iipaintengine import PaintSession

with PaintSession(256, 128, clear_argb=0xFFFFFFFF) as paint:
    paint.set_brush(size=12, color=0xFF3366CC)
    paint.pointer("press", 32, 64, 0.0)
    paint.pointer("release", 64, 64, 0.1)
    pixels = paint.pixels()       # 독립적인 행 우선 ARGB32 배열
    png_bytes = paint.encode("png")
```

`PaintSession.from_bytes()`는 입력 바이트를 디코딩한다. `pointer()`는 단조 시간과
압력을 받고 `Update`의 확정 여부, 활성 상태와 dirty 사각형을 반환한다. `undo()`,
`redo()`, `clear()`, `cancel()`, `advance_time()`과 네이티브 프리셋 바이트 읽기·쓰기를
제공한다. `Limits`는 이벤트와 비트맵 이력의 예산을 지정한다. 예산 초과는
`EngineError.code == "budget_exceeded"`이며 거부된 이벤트 전의 상태를 보존한다.
자동 저장 실패는 `EngineError.code == "io_failure"`이며, `EngineError.update.committed`가
참이면 편집과 Undo 이력은 이미 남아 있다. `pixels(preview=True/False)`는 모두 같은
실시간 비트맵을 복사한다. 예외가 발생해도 context manager가 네이티브 핸들을 해제한다. 같은 Python 객체의 호출은
직렬화된다. `width`와 `height`는 읽기 전용이며 `pixels()`와 `encode()`의 반환값은
세션과 독립적으로 소유한다.

이 API는 비트맵 세션에 한정된다. 마스크, 문서 레이어, BrushTools 전체 작성 렌더와
모든 태블릿 센서 필드는 현재 C++ API에서 제공한다. Python·C 어댑터의 자동 저장은
어댑터가 소유한 메모리 저장소에 적용된다. 실제 파일 경로는 열거나 쓰지 않으므로
호출자가 `encode()` 바이트의 영속 저장과 원자적 게시를 수행한다. C ABI의 버퍼는 명시된
`iip_buffer_free()`로 해제하며 하나의 네이티브 핸들에 대한 호출은 외부에서 직렬화한다.
설치 검사는 격리된 임시 prefix에서 순수 C 소비자와 Python 소비자를 실행한다. 현재
빌드와 검사는 이 머신에서의 결과이며 다른 플랫폼이나 실제 펜 입력의 검증은 아니다.

`python3 install.py --prefix <경로>`는 이미 빌드한 `build/`를 해당 prefix에 설치한다.
prefix를 생략하면 CMake 설정값을 사용하며, 이 명령 자체는 빌드나 테스트를 수행하지 않는다.
