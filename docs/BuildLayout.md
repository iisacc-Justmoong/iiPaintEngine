# Build layout

The module and its contract tests use the repository `build/` directory.
`IIPAINTENGINE_BUILD_EXAMPLES` defaults to `OFF`; example applications can be
enabled explicitly in the configured build. Image and fixture data
belong under `resources/`, rather than in the build directory. Most painting
tests use an in-memory `BitmapFileIO` and do not create files.
The compilation database is opt-in through `CMAKE_EXPORT_COMPILE_COMMANDS=ON`.

The installed-consumer and upgrade tests create uniquely named temporary
staging trees and generated consumer sources beneath `resources/.state/`.
Each fixture builds in its own `build/` and its consumer binaries run only as
automated tests. The tests remove their own trees on success; failed trees remain
available for diagnosis. Existing staging data is not removed. A build-only
verification does not run those tests.

A compatibility link under `build/` may temporarily retain a previously staged
package while an existing application build references it. Recovered project
data is kept separately under the ignored `resources/.recovery/` directory.

설치 패키지는 현재 `AGENTS.md`를 포함하며 기존 `AGENT.md` 경로도 유지한다.
소스에 별도 `AGENT.md`가 없으면 현재 `AGENTS.md`의 바이트를 그 경로에 설치한다.
업그레이드 검사는 두 문서가 각각 선택된 소스와 일치하는지도 확인한다.
