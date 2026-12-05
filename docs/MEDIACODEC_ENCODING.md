# LightCam Android MediaCodec Surface Encoding

**Document:** `docs/MEDIACODEC_ENCODING.md`  
**Implementation:** `android/LightCamSender/app/src/main/java/com/lightcam/sender/encoder/SurfaceVideoEncoder.kt`  
**Date:** 6 December 2026

## 1. Zero-Copy Surface Pipeline

- Configures `MediaFormat.KEY_COLOR_FORMAT = COLOR_FormatSurface` and binds `MediaCodec.createInputSurface()` directly as the `VirtualDisplay` output surface—avoiding CPU bitmap reads and RGBA-to-YUV conversions.
- Signals `KEY_COLOR_STANDARD` (`BT709` / `BT601`), `KEY_COLOR_RANGE` (`LIMITED` / `FULL`), `KEY_PRIORITY = 0`, and `KEY_LOW_LATENCY = 1` (API 30+).
- Supports runtime bitrate adaptation via `MediaCodec.setParameters(PARAMETER_KEY_VIDEO_BITRATE)` and on-demand keyframes via `PARAMETER_KEY_REQUEST_SYNC_FRAME`.
- Emits `BUFFER_FLAG_CODEC_CONFIG` (SPS/PPS/VPS) inside LCMP v1.1 `StreamConfig` before video frames so Windows decoders and MP4/MKV muxers receive valid initialization data.
