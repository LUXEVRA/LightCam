# LightCam Decoder & Renderer Interface Specification

**Document:** `docs/DECODER_RENDERER_INTERFACES.md`  
**Implementation:** `src/media/decoder/video_decoder_interface.hpp`, `src/media/renderer/video_renderer_interface.hpp`  
**Date:** 6 December 2026

## 1. `IVideoDecoder` Contract

`IVideoDecoder` abstracts all video decode backends behind a single portable interface:
- **Capability & Negotiation:** `backend_type()`, `capability_state()` (`DETECTED` / `VERIFIED` / `UNAVAILABLE` / `NOT TESTED`), `supported_codecs()`, and `negotiate_codec(codec, width, height)`.
- **Lifecycle & Streaming:** `initialize(DecoderInitConfig)`, `submit_packet(MediaPacket)`, `retrieve_frame()` returning `DecodedVideoFrame` (either GPU surface handle `ID3D11Texture2D*` for zero-copy D3D11 rendering or `SharedImmutableBuffer` CPU planes for software fallback), `flush()`, `shutdown()`, and `telemetry()`.
- **Planned Backends:** `D3D11Hardware`, `FFmpeg` (LGPL build), `MediaFoundation`, and `SoftwareFallback`.

## 2. `IVideoRenderer` Contract

`IVideoRenderer` abstracts presentation surfaces and color-space conversion:
- **Capabilities:** `backend_type()`, `capability_state()`, and `supports_zero_copy_gpu_surfaces()`.
- **Lifecycle & Presentation:** `initialize(RendererInitConfig)`, `resize_surface(width, height)`, `render_frame(DecodedVideoFrame)` (preserving BT.601/BT.709 color space and portrait/landscape orientation), `shutdown()`, and `telemetry()`.
- **Planned Backends:** `D3D11Renderer` (primary Windows NV12 shader path) and `OpenGLFallback`.

## 3. Milestone 3 Honest Status

In Milestone 3, concrete Windows D3D11, Media Foundation, and FFmpeg runtime backends are **NOT IMPLEMENTED** and are represented by `PlaceholderDecoderBackend` and `PlaceholderRendererBackend`, both of which explicitly report `CapabilityState::NotTested` on Linux.
