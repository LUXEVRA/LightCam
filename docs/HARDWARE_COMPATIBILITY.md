# LightCam Hardware Compatibility & Milestone 0 Audit Report

**Document:** `docs/HARDWARE_COMPATIBILITY.md`  
**Milestone:** Milestone 0 — Architecture & Hardware Audit  
**Status:** Architecture Complete; Local Hardware Probe Pending Execution on Dev PC  
**Date:** 6 December 2026

## 1. Milestone 0 Audit Scope & Transparency Notice

> **Environment Limitation (No Fabricated Results):** This Milestone 0 workspace runs in an isolated cloud Linux sandbox with **no direct access to your local Windows 10 PC, installed NVIDIA GT 710 driver, local build toolchain, or USB-connected Samsung M17 5G**. In strict compliance with LightCam's engineering rules, no live driver capabilities, Windows build numbers, toolchain versions, or Android `MediaCodec` outputs have been invented or simulated. Every unverified live measurement is marked **`NOT TESTED`**.

Section 3 provides the exact **read-only** PowerShell and ADB audit commands to run on your Windows 10 PC (zero installations, zero driver changes, zero Android setting modifications). Once you paste the command output, this document will be updated with verified live facts before Milestone 1 begins.

## 2. Development Test Rig Audit (`i3-9100F` / `GT 710` / `Samsung M17 5G`)

This machine is the **development and testing rig only**—never the performance ceiling for LightCam's architecture.

### 2.1 Windows PC Hardware & OS Audit

| Audit Item | User-Reported Baseline | Live Verified Value | Verification API / Method | Status |
|---|---|---|---|---|
| Operating System | Windows 10 | Pending local read-only query | `RtlGetVersion` / `Get-ComputerInfo` | **NOT TESTED** |
| CPU Model & Topology | Intel Core i3-9100F (4C/4T, no Intel iGPU) | Pending local read-only query | `GetLogicalProcessorInformationEx` | **NOT TESTED** |
| System RAM | 8 GB | Pending local read-only query | `GlobalMemoryStatusEx` | **NOT TESTED** |
| GPU Model & VRAM | NVIDIA GeForce GT 710 (2 GB) | Pending local read-only query | `IDXGIAdapter1::GetDesc1` | **NOT TESTED** |
| GPU Driver Version | Unknown (Kepler legacy R470 branch expected) | Pending local read-only query | DXGI / `Win32_VideoController` | **NOT TESTED** |
| D3D11 Feature Level | Direct3D 11 expected | Pending local read-only query | `D3D11CreateDevice` | **NOT TESTED** |
| DXVA2 / D3D11 Video Decoders | Kepler `GK208` PureVideo VP5 baseline: H.264 HW decode; no fixed-function HEVC/AV1 HW decode | Must be queried on installed driver | `ID3D11VideoDevice::GetVideoDecoderProfile` + `CheckVideoDecoderFormat` | **NOT TESTED** |
| Media Foundation HW MFTs | Adapter-bound HW decoders/encoders | Must be queried on installed driver | `MFTEnum2` (`MFT_ENUM_FLAG_HARDWARE` + `MFT_ENUM_ADAPTER_LUID`) | **NOT TESTED** |
| Connected Display Modes | Unknown monitor resolution & refresh rate | Pending local read-only query | `IDXGIOutput::GetDisplayModeList` | **NOT TESTED** |

### 2.2 NVIDIA GT 710 (`GK208`) Architectural Baseline vs. Verification Requirements

Based on published NVIDIA PureVideo / Kepler architecture documentation ([Nvidia PureVideo](https://en.wikipedia.org/wiki/Nvidia_PureVideo)):

- **Known architectural constraints (subject to live driver confirmation):**
  - The GT 710 (`GK208` die) uses **PureVideo HD 5 (VP5)** fixed-function video decode hardware.
  - VP5 supports hardware **H.264 (AVC)** decoding (up to 4K resolution on supported drivers, subject to driver and 2 GB VRAM limits), MPEG-2, and VC-1.
  - VP5 **does not include fixed-function H.265 (HEVC) or AV1 hardware decoding**. Any HEVC or AV1 stream on this GPU must either fall back to CPU decoding on the i3-9100F (which is 4-core/4-thread with no QuickSync iGPU) or negotiate H.264 from the Android sender.
  - Because NVIDIA moved Kepler desktop GPUs to the legacy R470 driver branch, modern CUDA/NVDEC SDK calls may behave differently than on Turing/Ada GPUs; LightCam must therefore rely on standard **D3D11 Video (`ID3D11VideoDevice`)** and **Media Foundation (`MFTEnum2`)** runtime capability queries rather than GPU-model lookup tables.
- **Verified live decode status on your installed driver:** **NOT TESTED** (must be confirmed via `dxdiag`, FFmpeg `d3d11va` probe, and Milestone 1 `LightCam.Diagnostics` probe).

### 2.3 Android Device Audit (`Samsung M17 5G`)

| Audit Item | User-Reported Baseline | Live Verified Value | Verification API / ADB Command | Status |
|---|---|---|---|---|
| Manufacturer & Model | Samsung M17 5G | Pending local ADB query | `adb shell getprop ro.product.model` | **NOT TESTED** |
| Android Version & API Level | Unknown | Pending local ADB query | `getprop ro.build.version.release` / `.sdk` | **NOT TESTED** |
| Physical Display Resolution | Unknown | Pending local ADB query | `adb shell wm size` / `Display.Mode` | **NOT TESTED** |
| Display Refresh Rate(s) | Unknown | Pending local ADB query | `adb shell dumpsys display` | **NOT TESTED** |
| Hardware Video Encoders (H.264 / HEVC / AV1) | Unknown | Pending local ADB query | `MediaCodecList` / `dumpsys media.player` | **NOT TESTED** |
| Max Encoder Dimensions, Profiles, Levels, Bitrates | Unknown | Pending local ADB query | `MediaCodecInfo.VideoCapabilities` | **NOT TESTED** |
| USB & Wireless Capabilities | Unknown (USB 2.0 vs. 3.x, Wi-Fi band, AOA) | Pending local ADB query | `UsbManager` / `ConnectivityManager` | **NOT TESTED** |
| Audio Playback Capture Policy | Dependent on Android version & target app | Pending local ADB query | `AudioPlaybackCaptureConfiguration` | **NOT TESTED** |

### 2.4 Local Build Toolchain & SDK Compatibility Audit

| Tool / SDK | Required Compatibility Baseline | Installed Local Version | License / Notes | Status |
|---|---|---|---|---|
| Windows SDK | Windows 10 SDK (10.0.19041+) or Windows 11 SDK | Pending local audit | Required for DXGI, D3D11 Video, MF, WASAPI | **NOT TESTED** |
| MSVC Compiler | Visual Studio 2022 (MSVC v143, C++20 x64) | Pending local audit | Primary desktop compiler | **NOT TESTED** |
| CMake | CMake 3.24+ | Pending local audit | Preset-driven modular build | **NOT TESTED** |
| Qt 6 | Qt 6.5+ LTS (Widgets, Core, Gui, Network) | Pending local audit | LGPLv3 dynamic linking; exclude GPL-only add-ons | **NOT TESTED** |
| FFmpeg | FFmpeg 6.x / 7.x LGPL build (`--disable-gpl --disable-nonfree`) | Pending local audit | Shared DLLs (`avcodec`, `avformat`, `avutil`, `swscale`) | **NOT TESTED** |
| Android SDK & Platform Tools | `adb` (official platform-tools), Compile SDK 34/35 | Pending local audit | Required for ADB transport & Android 14+ MediaProjection | **NOT TESTED** |

## 3. Read-Only Local Audit Commands (Run on Your Windows 10 PC)

These commands are **strictly read-only**: they do not install software, alter drivers, or modify Android settings. Run them in Windows PowerShell and paste the output to complete the live Milestone 0 audit.

```powershell
# 1. Windows OS, CPU, RAM, and GPU Driver (Read-Only)
Get-CimInstance Win32_OperatingSystem | Select-Object Caption, Version, BuildNumber, OSArchitecture
Get-CimInstance Win32_Processor | Select-Object Name, NumberOfCores, NumberOfLogicalProcessors
Get-CimInstance Win32_ComputerSystem | Select-Object @{N='RAM_GB';E={[math]::Round($_.TotalPhysicalMemory/1GB,2)}}
Get-CimInstance Win32_VideoController | Select-Object Name, DriverVersion, DriverDate, AdapterRAM, CurrentHorizontalResolution, CurrentVerticalResolution, CurrentRefreshRate

# 2. Toolchain Presence Check (Read-Only)
foreach ($cmd in @('cmake','cl','qmake6','qmake','ffmpeg','adb','scrcpy','javac','gradle')) {
    $found = Get-Command $cmd -ErrorAction SilentlyContinue
    if ($found) { Write-Output "$cmd : $($found.Source)" } else { Write-Output "$cmd : NOT FOUND" }
}
if (Get-Command ffmpeg -ErrorAction SilentlyContinue) {
    ffmpeg -hide_banner -hwaccels
    ffmpeg -hide_banner -decoders | Select-String -Pattern "h264|hevc|av1"
}

# 3. DirectX / DXVA Capability Snapshot (Read-Only text export to Desktop)
dxdiag /t "$env:USERPROFILE\Desktop\lightcam_dxdiag.txt"

# 4. Connected Samsung M17 5G Read-Only ADB Audit (Requires USB Debugging Authorized)
adb devices -l
adb shell getprop ro.product.manufacturer
adb shell getprop ro.product.model
adb shell getprop ro.build.version.release
adb shell getprop ro.build.version.sdk
adb shell wm size
adb shell wm density
adb shell dumpsys display | Select-String -Pattern "mBaseDisplayInfo|supportedModes|refreshRate"
adb shell dumpsys media.codec | Select-String -Pattern "encoder|avc|hevc|av01|max-size|frame-rate"
```

## 4. Multi-Tier Hardware Compatibility Matrix

LightCam's architecture supports all tiers dynamically through runtime probing—never hardcoding caps from the development PC.

| Hardware Class | Representative Specs | Expected HW Decode | Architectural Profile Support | Verified Status |
|---|---|---|---|---|
| **Dev Rig (Legacy Entry)** | Win10, i3-9100F, 8 GB RAM, GT 710 2 GB | H.264 (VP5); no HEVC/AV1 HW decode | Dynamic up to verified H.264 HW/SW limits | **NOT TESTED** |
| **Modern Integrated GPU** | Win10/11, Intel Core 11th+ (UHD/Iris Xe) or AMD Ryzen 5000+ iGPU, 16 GB RAM | H.264, HEVC 8/10-bit, AV1 (Xe/RDNA2+) | 1080p60, 1440p60, 2160p30/60 where verified | **NOT TESTED** |
| **Mid-Range Discrete GPU** | Win10/11, 6–8C CPU, 16 GB RAM, GTX 1650 / RTX 3050 / RX 6600 | H.264, HEVC, AV1 (RTX 30+/RX 6000+) | All 6 profiles + high-bitrate H.264/HEVC | **NOT TESTED** |
| **High-End Creator PC** | Win11, 8C+ CPU, 32 GB RAM, RTX 4060+ / RX 7600+ / Intel Arc | Full H.264, HEVC, AV1 4K60/8K + Win11 Virtual Camera | All 6 profiles, native 90/120 Hz, visually lossless, OBS + multi-device | **NOT TESTED** |
| **Android Devices** | Samsung M17 5G + Pixel / Snapdragon / Dimensity / Exynos | Probed via `MediaCodecList` & `Display.Mode` | Native, 1080p30/60, 1440p30/60, 2160p30/60 (upscaled labeled accurately) | **NOT TESTED** |

## 5. USB & Wireless Transport Compatibility Policy

- **USB Primary Path:** Official ADB (`adb forward`) is the primary low-latency transport across all Android versions and vendors.
- **AOA / WinUSB / libusb:** Treated as an optional, feature-flagged experimental transport. Android Open Accessory (AOA) is not supported uniformly across all devices; ADB fallback is mandatory. LightCam will **never silently install or replace USB drivers**. Any optional driver installation must be explicit, signed where required, reversible, and documented.
- **Wireless Path:** Local LAN discovery, explicit pairing (QR/short-lived code), TLS control channel, active RTT/throughput monitoring, automatic reconnection, and policy-aware adaptive bitrate.

## 6. Milestone 2 Integration Status

- `LightCam.IntelligentQualityEngine` now consumes `hardware_report.json` produced by `LightCam.Diagnostics` via `src/quality_engine/diagnostics_importer.cpp`.
- All four capability states (`DETECTED`, `VERIFIED`, `UNAVAILABLE`, `NOT TESTED`) are preserved end-to-end; `NOT TESTED` fields are never upgraded to `VERIFIED`.
- Live Windows 10 (`i3-9100F` / `GT 710 2 GB`) and `Samsung M17 5G` hardware probes remain `NOT TESTED` under the cloud-first workflow until executed on Windows hardware.
