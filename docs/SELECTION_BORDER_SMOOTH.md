# 선택 마스크의 중앙 테두리와 부드럽게 하기 계약

상태: iiPaintEngine 0.5.6에 중앙 테두리와 중앙값 부드럽게 하기를 구현했다. 기존 `SelectionMorphologyKind::Border`는 입력 안쪽의 테두리만 반환하며 아래의 중앙 테두리 연산을 대신하지 않는다.

중앙 테두리는 호출자가 소유한 유한 `RasterSelectionData`와 1~200의 정수 너비를 받아 독립된 8비트 마스크를 반환한다. 정사각 이웃의 최대값으로 구한 바깥 영역에서 최소값으로 구한 안쪽 영역을 뺀다. 짝수 너비는 경계의 안팎에 절반씩 할당하고 홀수 너비의 남는 한 픽셀은 바깥에 할당한다. 캔버스 바깥은 선택되지 않은 값으로 취급하고 결과는 입력 경계로 제한한다. 이는 [Photoshop의 중앙 테두리 동작](https://helpx.adobe.com/ph_fil/photoshop/desktop/make-selections/refine-modify-selections/create-selection-around-selection-border.html)을 따르는 명시적인 이산화 규칙이며 Photoshop과 픽셀 단위로 동일하다고 주장하지 않는다.

부드럽게 하기는 1~100의 정수 반경과 같은 소유권의 마스크를 받아 각 픽셀을 중심으로 한 정사각 이웃의 중앙값을 반환한다. 캔버스 바깥은 0이고 이웃의 샘플 수는 홀수이므로 동률은 없다. 이진 선택에서는 선택된 샘플이 과반수인 경우에만 선택되어 [Photoshop의 Smooth 설명](https://helpx.adobe.com/uk/photoshop/desktop/make-selections/refine-modify-selections/clean-up-stray-pixels-in-color-based-selection.html)과 같은 다수결 의미를 갖는다. 부분 선택의 회색조에는 중앙값을 적용한다. 실제 Photoshop의 이웃 모양이나 반투명 픽셀 처리와의 일치는 검증하지 않았다.

각 연산은 하나의 실행 메서드에서 입력과 명시적 작업·메모리 예산만 읽는다. 입력 버퍼를 수정하거나 파일·전역 상태에 접근하지 않으며, 유효하지 않은 범위·입력·예산 초과·할당 실패에서는 부분 결과 없이 오류를 반환한다. 호출자는 소유권, 수명과 동시 접근을 관리하고 서로 다른 불변 입력에 대한 동시 호출은 안전하다. C++ API와 독립된 C ABI 및 Python API는 같은 계산·검증 계약을 사용한다.

자동 검사는 중심 테두리의 짝수·홀수 너비, 캔버스 경계, 구멍과 부분 선택, 중앙값의 이진·회색조 결과, 크기와 예산 오류, 입력 보존을 검증한다. 기존 안쪽 테두리 API의 결과와 호환성은 유지한다. 소비자 채택은 SDK의 빌드·검사·버전 및 별도 설치를 마친 뒤 진행한다.

C++ 진입점은 `SelectionCenteredBorder::execute`와 `SelectionMedianSmoother::execute`이다. 호출자는 입력 마스크, 너비 또는 반경, `SelectionNeighborhoodBudget`의 최대 픽셀 수·작업량·임시 메모리 바이트를 명시한다. 정상 결과, 입력 오류, 예산 초과 및 할당 실패를 구별한다.

macOS arm64의 브러시 도구 포함 전체 SDK 자동 검사 86/86, 별도 설치본의 C++·C·브러시 도구·Python 소비자 검사 4/4와 Windows x64·Linux x86-64 교차 빌드를 통과했다. 설치 소비자 검사는 기존 SDK 디렉터리가 앞서는 `DYLD_LIBRARY_PATH`를 제거한 환경에서 수행했다. Windows 가져오기 라이브러리에서 두 C++ 진입점과 C ABI 심볼을 확인했다. 교차 빌드 대상 OS의 실제 실행은 검증하지 않았다.
