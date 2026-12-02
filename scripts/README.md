# Nova OS Development Scripts

Helper scripts for inspecting dependencies, configuring CMake/Ninja, compiling, running tests, and launching the `nova-shell` prototype.

- `check-deps.sh` — Checks installed build tools and prints the exact Fedora `dnf5` command for any missing packages (never installs packages).
- `configure.sh` — Runs `cmake --preset dev-debug`.
- `build.sh` — Builds C++20/Qt 6 targets and runs `cargo check` if Cargo is available.
- `test.sh` — Runs `ctest` (Qt Test, QML QuickTest, GoogleTest) and `cargo test`.
- `run-shell.sh` — Launches the compiled `nova-shell` prototype.
