# Nova OS - Permanent Instructions

You are developing Nova OS, a public Linux distribution.

Visual target: macOS Tahoe.
Foundation: Fedora Linux x86_64.

Technologies:
- Linux kernel
- Wayland
- KWin
- Qt 6 / QML
- C++20
- Rust
- RPM / DNF5
- Fedora Kickstart
- Lorax

Engineering rules:
1. Build real working functionality.
2. No fake UI implementations.
3. Compile every module.
4. Write automated tests.
5. Document every feature.
6. Maintain modular architecture.
7. Preserve existing working code.
8. Never claim untested functionality works.
9. Never copy proprietary Apple code or assets.
10. Never execute destructive system commands.
11. Never format disks or modify boot configuration.
12. Never expose credentials or API keys.

Always read docs/ARCHITECTURE.md before implementing
major components.

Follow docs/ROADMAP.md.

Work in small independently testable milestones.
