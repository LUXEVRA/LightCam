# LightCam Video Pipeline & Quality Engine Integration

**Document:** `docs/VIDEO_PIPELINE_INTEGRATION.md`  
**Implementation:** `src/quality_engine/runtime_pipeline_bridge.hpp`, `src/quality_engine/runtime_pipeline_bridge.cpp`  
**Date:** 6 December 2026

## 1. End-to-End Integration Flow

1. `AdbTransportBridge` / `WirelessTransportManager` receives LCMP v1 packets via `PacketStreamParser`.
2. `MediaPipelineFanout` routes immutable packets to `PreviewFrameQueue` and (independently) `RecordingPacketQueue`.
3. `WindowsMfD3D11Decoder` decodes preview packets into GPU-resident NV12 `DecodedVideoFrame`s, preserving timestamps, orientation, and BT.601/BT.709 color space.
4. `WindowsD3D11Renderer` renders NV12 frames directly to the D3D11 swap chain.
5. `RuntimePipelineBridge` aggregates live `IVideoDecoder`, `IVideoRenderer`, and `FrameTelemetryTracker` data into `RuntimePipelineStatus` for `LightCam.IntelligentQualityEngine` and the future Performance Dashboard—strictly separating `requested_fps` from `delivered_fps`, `requested_resolution` from `actual_output_resolution`, and `hardware_decode_active` from `software_fallback_active`.
