# LightCam End-to-End Android-to-Windows Integration

**Document:** `docs/END_TO_END_INTEGRATION.md`  
**Implementation:** `src/integration/android_windows_session.hpp/.cpp`  
**Date:** 6 December 2026

## 1. End-to-End Data Flow

1. Android `MediaProjectionCaptureService` captures the screen via `VirtualDisplay` → `SurfaceVideoEncoder` (`COLOR_FormatSurface`).
2. On first `BUFFER_FLAG_CODEC_CONFIG`, Android transmits an `LCMP v1.1 StreamConfig` packet over `LocalServerSocket("lightcam_media")` (bridged by Windows `AdbTransportBridge`) or authenticated TLS LAN.
3. Windows `AndroidWindowsSession` deserializes & validates `StreamConfigV11`, negotiates against Windows decoder capabilities, initializes `IVideoDecoder` with SPS/PPS/VPS extradata, routes video packets through `MediaPipelineFanout` (`PreviewFrameQueue` + `RecordingPacketQueue`), renders via `IVideoRenderer` (preserving BT.601/BT.709 and Limited/Full color range), and reports live metrics through `RuntimePipelineBridge`.

## 2. Production Readiness Disclaimer

Portable C++20 integration tests (`test_milestone6_integration`) pass with mock transport/decoder/renderer fixtures. **LightCam is NOT yet declared production-ready** until the compiled Android APK and compiled Windows MSVC x64 binary have been streamed and benchmarked together on physical hardware.
