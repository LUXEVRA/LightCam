# LightCam Android Compatibility & Honest Reporting Policy

**Document:** `docs/ANDROID_COMPATIBILITY.md`  
**Date:** 6 December 2026

- **Minimum Target:** Android 10 (API 29) for `AudioPlaybackCapture` and hardware `MediaCodecInfo` APIs; compiles and targets Android 15 (API 35) with Android 14+ foreground-service compliance.
- **No Universal 4K60 Claims:** Every device's actual H.264, HEVC, and AV1 encoder limits, bitrate ranges, profiles, levels, and supported refresh rates are queried dynamically via `DeviceCapabilityProbe.kt`.
- **Upscaling Honesty:** `AndroidDeviceCapabilityReport.isUpscaledTarget()` and Windows `classify_resolution()` ensure phones with 1080p physical displays never advertise upscaled 4K output as native 4K detail.
- **Physical Device Matrix:** Samsung M17 5G and additional vendor devices remain **`NOT TESTED`** until APK deployment and real USB/Wi-Fi runs.
