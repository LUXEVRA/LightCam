# LightCam.Diagnostics (Milestone 1 — Standalone Hardware Capability Utility)

`LightCam.Diagnostics` is a standalone, strictly read-only C++20 hardware probe for Windows 10/11 (x64) and ADB-connected Android devices. It has **zero third-party library dependencies** (standard C++20 + Windows inbox SDK libraries only), keeping compile times fast and memory usage minimal on 4-core / 8 GB RAM machines such as an Intel Core i3-9100F with an NVIDIA GT 710.

## Safety Guarantees

- **Strictly read-only:** Never installs drivers, never replaces USB drivers, never modifies Windows registry/settings, and never alters Android system settings.
- **No fabricated capabilities:** Every hardware codec, resolution, and frame rate is classified strictly as `DETECTED`, `VERIFIED`, `UNAVAILABLE`, or `NOT TESTED`.
- **Completely standalone:** Separate from the main LightCam desktop app, video engine, and screen mirroring pipeline.

## Build on Windows 10 / 11 (MSVC x64)

### Prerequisites
- Visual Studio 2022 (Desktop development with C++ workload, MSVC v143 x64, Windows 10/11 SDK)
- CMake 3.24+
- Optional: Official Android `platform-tools` (`adb.exe`) in `PATH` or passed via `--adb`

### Configure, Build, and Run Tests
```powershell
cmake --preset msvc-x64-release
cmake --build --preset msvc-x64-release
ctest --preset msvc-x64-release
```

### Run on Your Hardware
```powershell
.\build\msvc-x64-release\Release\lightcam_diagnostics.exe --out-dir .\audit_output
```

Optional flags:
- `--out-dir <path>` : Output directory for `hardware_report.json` and `HARDWARE_COMPATIBILITY.md` (default: current directory)
- `--adb <path>`     : Explicit path to `adb.exe` (default: searches `adb` in `PATH`)
- `--redact`         : Redacts Android device serial numbers in generated reports
- `--help`           : Prints usage help

## Outputs

1. `hardware_report.json` — Machine-readable full audit report (ready for `LightCam.IntelligentQualityEngine` in Milestone 2).
2. `HARDWARE_COMPATIBILITY.md` — Human-readable compatibility report with explicit `DETECTED` / `VERIFIED` / `UNAVAILABLE` / `NOT TESTED` status tags and 6-profile (`1080p30/60`, `1440p30/60`, `4K30/60`) readiness assessment.
