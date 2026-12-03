# Contributing to Nova OS

Thank you for your interest in **Nova OS**! Nova OS is an experimental, open-source Linux desktop and distribution project built on Fedora Linux, Wayland, KWin, Qt 6 / QML, C++20, and Rust.

Please also read [docs/CONTRIBUTING.md](docs/CONTRIBUTING.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) before submitting significant changes.

## Project Ground Rules

1. **Original Code & Assets Only:** Do not copy proprietary Apple source code, binaries, fonts, trademarks, or copyrighted assets. Keep all code, icons, shaders, and documentation original or properly attributed under compatible open-source licenses.
2. **Honesty in Documentation & Status:** Do not mark unimplemented or unverified features as working, create fake UI stubs pretending a backend works, or claim tests passed without running them.
3. **Privilege & Security Hygiene:**
   - GUI applications and `nova-shell` must never run as `root`.
   - Never shell out to `sudo` or `pkexec` from QML; use typed D-Bus interfaces and Polkit policies.
   - Never commit credentials, API keys, private signing keys, or local filesystem paths.
4. **Non-Destructive Testing:** Never write tests or scripts that mutate host disks, partitions, bootloaders, or system configuration.

## Getting Started (Fedora Linux x86_64)

1. Check required toolchain packages:
   ```bash
   ./scripts/check-deps.sh
   ```
2. Build C++20/Qt 6 components and Rust workspace:
   ```bash
   ./scripts/build.sh
   cargo test --manifest-path system/Cargo.toml --all -j 2
   ```
3. Run the CTest suite (use `-j 1` or `-j 2` on 8 GB RAM machines):
   ```bash
   QT_QPA_PLATFORM=offscreen ctest --preset dev-debug -j 1 --output-on-failure
   ```
4. Validate Rust formatting and linting before opening a PR:
   ```bash
   cargo fmt --manifest-path system/Cargo.toml --all -- --check
   cargo clippy --manifest-path system/Cargo.toml --all-targets -- -D warnings
   ```

## Pull Request Guidelines

- Fork the repository and create a focused branch from `main`.
- Keep changes scoped and include tests for new or modified behavior.
- Update [docs/FEATURE_MATRIX.md](docs/FEATURE_MATRIX.md) if component status changes.
- Verify `git diff --check` reports no whitespace errors.
- Complete the checklist in the pull request template.

## Code of Conduct

All participants are expected to follow our [Code of Conduct](CODE_OF_CONDUCT.md).
