# Contributing to Nova OS

Thank you for helping build Nova OS. Currently, Nova OS is in **experimental stabilization (Phase 2–8 foundations)**—see [FEATURE_MATRIX.md](FEATURE_MATRIX.md) and [ROADMAP.md](ROADMAP.md) for exact component status.

---

## 1. Core Engineering & Legal Rules

All contributors must adhere strictly to these non-negotiable standards:
1. **100% Original Code & Assets:** Never copy proprietary Apple source code, leaked materials, macOS binaries, proprietary fonts (San Francisco / New York), or Apple trademarks/icons. Use original Nova branding and open-source/original assets only.
2. **Honesty in Documentation & Status:** Never mark unimplemented features as `Implemented`, create fake UI stubs pretending a backend works, or claim tests passed without running them.
3. **Security & Privilege Hygiene:**
   - Never run GUI applications as `root`.
   - Never introduce `sudo`/`pkexec` shell-outs from QML; use typed D-Bus interfaces + Polkit policies.
   - Never commit credentials, API keys, or private signing keys.
4. **Modular Architecture:** Follow the boundaries defined in [ARCHITECTURE.md](ARCHITECTURE.md) and our [Architecture Decision Records](decisions/ADR-0001-distribution-foundation.md).

---

## 2. Language & Code Standards

- **C++20 / C++23 (`NovaKit`, `nova-shell`, `nova-kwin-plugins`, `apps/*`):**
  - Build with CMake + Ninja; treat compiler warnings seriously (`-Wall -Wextra -Wpedantic`).
  - Format with `.clang-format`; follow Qt 6 memory ownership conventions (`QObject` parent trees / `std::unique_ptr`).
  - Isolate KWin private API usage inside `nova-kwin-bridge`.
- **QML (`NovaKit` & App UIs):**
  - Use `NovaKit` design tokens (`Theme`, glass materials, spacing) rather than hardcoding colors or pixel fonts.
  - Provide keyboard navigation and accessibility (`Accessible.name`, `Accessible.role`) on interactive controls.
- **Rust (`services/nova-*d`):**
  - Edition 2021+; zero `unsafe` blocks unless strictly required for FFI (e.g., `libdnf5` or `libc`) and documented with `// SAFETY:` comments.
  - Format with `cargo fmt` and pass `cargo clippy -- -D warnings`.

---

## 3. Architecture Decision Records (ADRs)

Significant architectural changes (new IPC protocols, new system daemons, storage/update changes, or core dependency shifts) require an ADR in `docs/decisions/ADR-XXXX-short-title.md` before implementation PRs are merged.

---

## 4. Development & PR Workflow (Planned)

1. Check [ROADMAP.md](ROADMAP.md) and [FEATURE_MATRIX.md](FEATURE_MATRIX.md) to align with the active phase.
2. Create a focused feature branch from `main` (avoid bundling unrelated refactors).
3. Include unit/integration tests covering new behavior (or document why a test requires physical hardware per [TESTING.md](TESTING.md)).
4. Update `FEATURE_MATRIX.md` status (`Planned` → `In development` → `Implemented`) only when backed by merged, verified code.
5. Ensure CI checks pass before requesting maintainer review.
