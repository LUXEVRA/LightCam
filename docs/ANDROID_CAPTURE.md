# LightCam Android Screen Capture & Foreground Service Lifecycle

**Document:** `docs/ANDROID_CAPTURE.md`  
**Implementation:** `android/LightCamSender/app/src/main/java/com/lightcam/sender/capture/MediaProjectionCaptureService.kt`  
**Date:** 6 December 2026

## 1. Permission & Android 14+ Compliance

- User explicitly grants screen capture via `MediaProjectionManager.createScreenCaptureIntent()` in `MainActivity`.
- `MediaProjectionCaptureService` starts an ongoing low-importance notification and calls `startForeground(..., ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION)` **before** acquiring the `MediaProjection` token (required on Android 14/API 34+).
- Registers `MediaProjection.Callback.onStop()` so OS revocation immediately releases `VirtualDisplay`, stops `SurfaceVideoEncoder`, closes transport sockets, and terminates the service cleanly.
- Never attempts to bypass `FLAG_SECURE` protected app surfaces.
