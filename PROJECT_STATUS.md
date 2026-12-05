# LightCam Project Status (Release Candidate `1.0.0-rc2`)

**Last Updated:** 6 December 2026  
**Unified Version:** `1.0.0-rc2` (Windows App `1.0.0-rc2`, Inno Setup Installer `1.0.0-rc2`, Android `versionName = 1.0.0-rc2` / `versionCode = 2`)  
**Production Readiness:** **NOT YET PRODUCTION-READY** — All 8 portable C++20 test suites, native AVCC Matroska (`.mkv`) muxer (verified with real 1920x1080 H.264 frames via `ffprobe` + full `ffmpeg` decode), Desktop AppController, and `ReceiverReady`/`StreamConfigAck` handshake pass Debug, Release (`-DNDEBUG`), and ASan+UBSan in cloud Linux. Live GitHub Actions execution (Windows MSVC x64 + Qt 6.7.3 + `windeployqt` + Inno Setup 6 + Android Gradle 8.9 APK), production TLS linking, and physical Android-to-Windows hardware streaming remain `NOT TESTED` until executed on GitHub Actions and physical hardware.

| Component | Implemented | Compiled | Tested | Hardware Verified |
|---|---|---|---|---|
| **M0:** Architecture & Specs (PRD intact) | Yes | N/A | N/A | N/A |
| **M1:** Standalone `LightCam.Diagnostics` | Yes | Linux g++ (MSVC CI configured) | **PASSED** (Debug/Release/ASan) | **NOT TESTED** |
| **M2:** `LightCam.Core` + `IntelligentQualityEngine` | Yes | Linux g++ (MSVC CI configured) | **PASSED** (Debug/Release/ASan) | **NOT TESTED** |
| **M3:** `LightCam.MediaPipeline` (LCMP v1, SPSC, queues) | Yes | Linux g++ (MSVC CI configured) | **PASSED** (Debug/Release/ASan) | **NOT TESTED** |
| **M4 & 4.1:** `LightCam.Transport` (Win32/WinSock ADB, Wireless TLS SM, LAN Discovery, Estimator) | Yes | Linux g++ (MSVC CI configured) | **PASSED** (Debug/Release/ASan) | **NOT TESTED** (SChannel/OpenSSL linking pending) |
| **M5 & 5.1:** Windows MF+D3D11 Decoder & D3D11 NV12/P010 Renderer | Yes | Linux g++ (MSVC CI configured) | Portable tests **PASSED** | **NOT TESTED** |
| **M6 & 6.1:** Android `LightCamSender` (`com.lightcam.sender`, `1.0.0-rc2`, `versionCode=2`, Kotlin, MediaProjection, Audio, Handshake, Gradle 8.9 wrapper config, optional signing) | Yes | C++20 **COMPILED**; Android Gradle `NOT TESTED` (offline sandbox; CI configured) | C++20 + Golden Vectors + Handshake **PASSED**; Kotlin JUnit `NOT TESTED` | **NOT TESTED** |
| **RC2 Packaging & CI:** `windeployqt` deployment (`deploy_windows.ps1`), Inno Setup 6 (`LightCam-Setup-x64.exe`), Portable ZIP (`LightCam-Windows-x64-Portable.zip`), GitHub CI + `v1.0.0-rc2` Prerelease workflow | Yes | YAML/PowerShell/ISS validated; live Windows & Android CI runs `NOT TESTED` until pushed | C++20 Debug/Release + `ffprobe`/`ffmpeg` MKV decode **PASSED** | **NOT TESTED** |
