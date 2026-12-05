# LightCam Independent Android Companion (`android/LightCamSender/`)

**Document:** `docs/ANDROID_SENDER.md`  
**Milestone:** Milestone 6 — Independent Android Companion  
**Date:** 6 December 2026

## 1. Architecture Overview

`android/LightCamSender/` is a standalone Kotlin Android project (`compileSdk = 35`, `minSdk = 29`, Gradle 8.7 + Kotlin 2.0):
- `DeviceCapabilityProbe.kt` — Queries live `Display.Mode` and `MediaCodecList` (H.264, HEVC, AV1 hardware vs. software encoders, max sizes, FPS, bitrates, profiles/levels, low-latency support).
- `MediaProjectionCaptureService.kt` — Android 14+ compliant foreground service (`FOREGROUND_SERVICE_MEDIA_PROJECTION`) managing `MediaProjection`, `VirtualDisplay`, orientation/resolution resize, and clean teardown.
- `SurfaceVideoEncoder.kt` — Zero-CPU-copy `COLOR_FormatSurface` `MediaCodec` encoder with dynamic bitrate updates, keyframe requests, BT.601/BT.709 & Limited/Full range signaling, and monotonic microsecond timestamps.
- `LcmpProtocol.kt` — Exact Kotlin binary implementation of LCMP v1 (48-byte header + CRC32) and LCMP v1.1 `StreamConfig` matching C++20.
- `SenderTransportClient.kt` — USB ADB `LocalServerSocket("lightcam_media")` listener + canonical SHA-256 X.509 certificate fingerprint helper for pinned TLS wireless pairing.

## 2. Build & Verification Status
- **Implemented (Kotlin Source):** Complete in `android/LightCamSender/`.
- **Compiled / Tested in this Linux sandbox:** **`NOT TESTED`** (Android SDK & Gradle are not installed in the offline cloud sandbox; GitHub Actions job `android-kotlin-gradle` in `.github/workflows/windows-msvc-ci.yml` is configured to run `gradle testDebugUnitTest assembleDebug`).
- **Hardware Verified:** **`NOT TESTED`** on physical Samsung M17 5G.
