# Nova OS Automated Test Suites

Contains:
- `unit/` — C++ unit tests using `Qt6::Test` and optional `GTest::gtest_main`.
- `qml/` — `Qt6::QuickTest` component verification for `Nova.DesignSystem`, `Nova.Dock`, and `Nova.Launchpad`.

Run via `scripts/test.sh` or `ctest --preset dev-debug` after compiling.
