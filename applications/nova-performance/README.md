# Nova Performance Center (`nova-performance` + `nova-performance-daemon`)

Hardware-aware monitoring and power-profile interface backed by the Rust `nova-performance` crate (`nova-perfd`) over D-Bus (`org.novaos.Performance1`) and Polkit.

## Components
- **Rust Telemetry Service (`system/nova-performance` / `nova-perfd`):** Reads real `/proc/stat`, `/proc/cpuinfo`, `cpufreq`, `/sys/class/hwmon`, `/sys/class/thermal`, Intel RAPL powercap (reporting permission policies honestly), `/proc/meminfo`, `/proc/pressure/memory` (PSI), `/sys/block/zram0/mm_stat`, `/proc/diskstats`, `/sys/class/drm`, Intel `i915` `gt_cur_freq_mhz`, `nvidia-smi` / NVML presence, `switcherooctl`, and `tuned` / PowerProfiles state.
- **D-Bus Service (`nova-performance-daemon` / `PerformanceService`):** Exports `org.novaos.Performance1` at `/org/novaos/Performance`, streams live deltas from `nova-perfd --interactive`, and enforces Polkit authorization (`org.novaos.performance.set-profile`) before profile mutations.
- **Unprivileged Qt 6 / QML GUI (`nova-performance`):** Connects solely via `Qt6::DBus` (`PerformanceClient`) and renders CPU & memory history graphs, per-core bars, thermal zones, GPU telemetry, PSI memory pressure guidance, disk activity, and safe profile selection (`Balanced`, `Performance`, `Power Saver`, `Custom` read-only policy explanation).
