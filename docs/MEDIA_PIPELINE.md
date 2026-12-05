# LightCam Portable Media Pipeline Architecture

**Document:** `docs/MEDIA_PIPELINE.md`  
**Milestone:** Milestone 3 — Portable Media Pipeline Foundation  
**Date:** 6 December 2026

## 1. Pipeline Topology

The portable C++20 media pipeline (`LightCam::MediaPipeline`) decouples wire framing, queue transport, preview presentation, recording passthrough, audio synchronization, and telemetry into independent, zero-copy components:

1. **Framed Ingestion (`src/media/framing/`):** `PacketStreamParser` parses incremental byte streams into `MediaPacket` objects backed by `SharedImmutableBuffer` (`std::shared_ptr<const std::vector<uint8_t>>`).
2. **Zero-Copy Fan-Out (`MediaPipelineFanout`):** Copies only the 48-byte header and increments the `SharedImmutableBuffer` reference count ($O(1)$, zero payload memcpy) to feed both preview and recording branches independently.
3. **Preview Branch (`PreviewFrameQueue`):** Bounded lock-free SPSC queue with `Normal` and `LowLatency` policies. Stale frames are discarded intentionally to cap latency and counted separately from processing drops.
4. **Recording Branch (`RecordingPacketQueue`):** Independent, deeper bounded lock-free SPSC queue preserving exact packet order and timestamps for encoded-stream passthrough muxing.
5. **Decoder & Renderer Abstractions (`IVideoDecoder`, `IVideoRenderer`):** Modular interfaces supporting D3D11, FFmpeg, Media Foundation, Software Fallback, and future OpenGL backends without coupling the pipeline core to Windows SDK headers.
6. **Audio Foundation (`src/media/audio/audio_pipeline.hpp`):** Portable `AudioPacket` and `AudioSyncMetadata` models with foundation interfaces for Android capture and Windows WASAPI playback (actual audio forwarding deferred to a later milestone).
7. **Atomic Telemetry (`PipelineTelemetry`):** Thread-safe counters for occupancy, high-water marks, stale discards, processing drops, recording overflows, parse/size errors, sequence discontinuities, and latency.

## 2. Scaling Beyond 1080p

No component in `LightCam::MediaPipeline` imposes a 1080p ceiling. Packet headers carry 16-bit frame width/height (supporting up to 8K), default payload caps are 16 MiB (accommodating high-bitrate 4K60 keyframes), and immutable shared buffers eliminate redundant 4K frame copies between preview and recording.
