# LightCam Release Notes — `1.0.0-rc2`

**Date:** 6 December 2026  
**Designation:** Release Candidate (`1.0.0-rc2`) — **GitHub Prerelease Only (Not Production `v1.0.0`)** until GitHub Actions binaries and physical Android-to-Windows streaming benchmarks pass end-to-end.

## Highlights in `1.0.0-rc2`
- **Automated Windows x64 Build, Deployment & Installer (`.github/workflows/windows-msvc-ci.yml`):**
  - Builds `LightCamDesktop.exe` and `lightcam_diagnostics.exe` with VS 2022 MSVC x64 + Qt 6.7.3 (`LIGHTCAM_REQUIRE_QT_UI=ON`) in Debug and Release (`--parallel 2`).
  - Runs official `windeployqt` (`packaging/deploy_windows.ps1`) and verifies `LightCamDesktop.exe --smoke-test` launches cleanly from the deployed directory.
  - Packages complete Qt runtime + docs into `LightCam-Windows-x64-Portable.zip` and compiles `LightCam-Setup-x64.exe` via Inno Setup 6 (`packaging/LightCam.iss`, strict required files with zero `skipifsourcedoesntexist`, Desktop & Start Menu shortcuts, uninstaller, no silent USB driver installation).
- **Automated Android APK Build & Verification:**
  - Builds `LightCamSender-1.0.0-rc2-debug.apk` (`com.lightcam.sender`, `versionCode = 2`, `versionName = 1.0.0-rc2`, `minSdk = 29`, `compileSdk/targetSdk = 35`) on `ubuntu-latest` with Temurin JDK 17 + Gradle 8.9 + Android SDK 35.
  - Verifies ZIP integrity, `AndroidManifest.xml`, package ID, version name, and debuggable flag via `aapt2`.
  - Supports optional secret-gated release signing (`ANDROID_KEYSTORE_BASE64`, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`) while keeping debug builds credential-free.
- **Tag-Triggered Prerelease Workflow (`.github/workflows/release-rc.yml`):**
  - Triggered by tag `v1.0.0-rc2`; publishes a GitHub Prerelease attaching `LightCam-Setup-x64.exe`, `LightCam-Windows-x64-Portable.zip`, and `LightCamSender-1.0.0-rc2-debug.apk` only after both Windows and Android builds pass.
- **Verified Playable H.264 Matroska (`.mkv`) Recording & Readiness Handshake:**
  - `MkvPassthroughMuxer` emits standard ISO/IEC 14496-15 AVCC `CodecPrivate` + 4-byte length-prefixed `SimpleBlock` payloads verified via `ffprobe` and full `ffmpeg -v error -f null -` decode (10 frames, `1920x1080`, zero errors).
  - Android audio (`RECORD_AUDIO`, `AndroidAudioCapture`) and `ReceiverReady` / `StreamConfigAck` handshake gating integrated.

## Remaining Blockers Before Final `v1.0.0` Production Tag
1. Confirm green execution of `.github/workflows/windows-msvc-ci.yml` and `.github/workflows/release-rc.yml` on GitHub Actions.
2. Link a production TLS provider (Windows SChannel or OpenSSL) into `ITlsProvider` and optional LGPL FFmpeg `libavformat` for `.mp4` muxing.
3. Run live physical Android-to-Windows streaming and recording benchmarks across all six video profiles (`1080p30/60`, `1440p30/60`, `4K30/60`) on Windows 10 (`i3-9100F` / `GT 710` / `Samsung M17 5G`) and higher-tier hardware.
