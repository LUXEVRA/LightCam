# LightCam Encoding, Decoding, Transport & Recording Architecture

**Document:** `docs/ENCODING_ARCHITECTURE.md`  
**Milestone:** Milestone 0 — Technical Architecture  
**Status:** Draft for Review  
**Date:** 6 December 2026

## 1. End-to-End Media Pipeline Overview

LightCam separates capture, encoding, transport, decoding, rendering, audio, and recording onto dedicated asynchronous threads connected by bounded queues. The Qt UI thread never performs blocking I/O, decoding, or rendering work.

1. **Android Capture & Encode (`LightCam.VideoCapture` + `LightCam.VideoEncoder`):**
   - Phase 1 baseline: Official `scrcpy` server managed as an external process for initial USB connectivity validation.
   - Target LightCam pipeline: `MediaProjection` creates a `VirtualDisplay` bound directly to a `MediaCodec` hardware input `Surface` (`COLOR_FormatSurface`), eliminating CPU-side RGBA-to-YUV conversion and memory copies.
2. **Framed Transport (`LightCam.Transport.USB` + `LightCam.Transport.Wireless`):**
   - Versioned binary packet header carrying `version`, `msg_type`, `session_id`, `track_id`, `seq_num`, `pts_us`, `dts_us`, `flags` (keyframe, codec config, color metadata), and `payload_len`.
   - USB (ADB forward primary; feature-flagged experimental AOA later) provides the lowest-latency high-bandwidth link; Wi-Fi uses explicit LAN pairing, TLS control, and active bandwidth/RTT probing.
3. **Windows Demux & Parallel Fan-Out:**
   - Incoming encoded video packets fan out immediately to two independent branches:
     - **Live Preview Branch:** Bounded SPSC queue → `LightCam.VideoDecoder` → `LightCam.Rendering`.
     - **Recording Branch:** Independent timestamp-aware queue → `LightCam.Recording` (encoded-stream passthrough muxer), ensuring preview stale-frame discards never drop frames from recordings.
4. **Windows Decode & GPU Render (`LightCam.VideoDecoder` + `LightCam.Rendering`):**
   - Hardware decode (D3D11VA / DXVA2 via FFmpeg LGPL or Media Foundation) outputs directly to GPU-resident `ID3D11Texture2D` NV12 surfaces.
   - A D3D11 pixel shader performs single-pass BT.601 / BT.709 YUV-to-RGB conversion directly onto the presentation swap chain without CPU readback.

## 2. Codec Evaluation & Selection Strategy

| Codec | Android Encoder Path | Windows Decoder Path | Selection Criteria |
|---|---|---|---|
| **H.264 / AVC** | `video/avc` (`MediaCodec` High Profile) | D3D11VA / DXVA2 / MF HW decode; FFmpeg SW fallback | Universal baseline; required fallback for legacy GPUs such as the GT 710 (`GK208` VP5) that lack HEVC/AV1 HW decode. |
| **H.265 / HEVC** | `video/hevc` (`MediaCodec` Main / Main10) | D3D11VA / MF HW decode (`D3D11_DECODER_PROFILE_HEVC_VLD_MAIN`) | Preferred for 1440p/4K and high-detail gaming when **both** endpoints verify stable hardware support. |
| **AV1** | `video/av01` (`MediaCodec` HW encoder only) | D3D11VA / MF HW decode (`D3D11_DECODER_PROFILE_AV1_VLD_PROFILE0`) | Enabled only when hardware encode and hardware decode are verified and measured encode/decode latency stays within budget. |
| **Experimental Lossless / Uncompressed** | Lossless codec profile or raw surface path (USB 3.x only) | Matching lossless decoder or direct texture upload | Strictly gated behind capability + bandwidth checks; never confused with standard lossy hardware encoders. |

**Benchmarking Rule:** LightCam never assumes a hardware encoder or decoder is faster or higher-quality than software on every driver. Each backend is benchmarked during hardware probing and can be overridden in `CUSTOM` mode.

## 3. Android `MediaCodec` High-Quality Configuration

- **Capability Probing:** Query `MediaCodecList(REGULAR_CODECS)` and inspect `MediaCodecInfo.CodecCapabilities.getVideoCapabilities()` (`areSizeAndRateSupported`, `getAchievableFrameRatesFor`, `getBitrateRange`, `getWidthAlignment`, `getHeightAlignment`) and `EncoderCapabilities.isBitrateModeSupported()`.
- **Surface Input & Color Metadata:** Configure `COLOR_FormatSurface`, set `KEY_COLOR_STANDARD` (`COLOR_STANDARD_BT709` for HD/QHD/4K, `COLOR_STANDARD_BT601_PAL`/`NTSC` for SD), `KEY_COLOR_TRANSFER`, and `KEY_COLOR_RANGE`.
- **Bitrate & Frame Pacing:** Support VBR (preferred for quality headroom) and CBR (for strict bandwidth caps); dynamically update bitrate via `MediaCodec.setParameters(PARAMETER_KEY_VIDEO_BITRATE)` without restarting the encoder.
- **Low-Latency Options:** Enable `KEY_LOW_LATENCY` (Android 11+) and `KEY_PRIORITY = 0` (real-time) when supported by the vendor codec, and configure sensible I-frame intervals (`KEY_I_FRAME_INTERVAL`) with on-demand keyframe requests (`PARAMETER_KEY_REQUEST_SYNC_FRAME`) after packet loss or recording start.

## 4. Windows Decoding & GPU Rendering Architecture

- **Hardware Detection:** Query `ID3D11VideoDevice::GetVideoDecoderProfileCount`, `GetVideoDecoderProfile`, `CheckVideoDecoderFormat`, and `MFTEnum2(MFT_ENUM_FLAG_HARDWARE)` bound to the active adapter's `LUID`.
- **Zero-Copy Decode-to-Render:** Bind the FFmpeg `AV_HWDEVICE_TYPE_D3D11VA` (or Media Foundation `IMFDXGIDeviceManager`) context to the same `ID3D11Device` used by `LightCam.Rendering` (with `ID3D10Multithread::SetMultithreadProtected(TRUE)`), avoiding GPU-to-CPU-to-GPU copies.
- **Software Fallback:** When hardware decode is unavailable or returns driver errors (e.g., HEVC on GT 710), fall back cleanly to multithreaded FFmpeg software decoding with user-visible status in the Performance Dashboard.

## 5. Frame Drop Prevention & Queue Discipline

| Pipeline Stage | Thread | Queue Policy | Drop / Discard Accounting |
|---|---|---|---|
| Transport Receive & Demux | `TransportThread` | Bounded packet ring buffer | Logs `transport_dropped` on malformed/corrupt/timed-out packets |
| Video Decode | `DecodeThread` | Bounded compressed-packet queue (keyframe-aware) | Logs `decode_dropped` on decoder errors or unrecoverable gaps |
| Video Render | `RenderThread` | Depth 1–2 (`LOW LATENCY`) or 2–3 (`AUTO QUALITY`) | Deliberate latency-cap drops logged as `stale_discarded`; VSync/present misses logged as `render_dropped` |
| Recording Mux | `RecordThread` | Separate bounded packet queue (sized for disk I/O bursts) | Logs `record_dropped` independently; never coupled to preview discards |

## 6. Recording, Audio & OBS Integration

- **Passthrough Recording (`LightCam.Recording`):** Muxes original encoded H.264/HEVC/AV1 video packets and AAC/Opus/PCM audio packets directly into **MP4** or **MKV** (using FFmpeg `libavformat` LGPL) with zero video re-encoding whenever container compatibility allows. Optional transcode fallback is isolated and clearly indicated.
- **Synchronized Audio (`LightCam.Audio`):** Captures Android playback audio (subject to Android `AudioPlaybackCapture` app policies) and optional microphone audio, outputs via Windows **WASAPI**, and tracks A/V sync offset continuously against shared monotonic timestamps.
- **OBS Integration (`LightCam.OBS`):**
  - **V1:** Clean, borderless-capable D3D11 preview window optimized for OBS Window Capture at exact source/output resolution.
  - **Later Phase:** Standalone **GPLv2** OBS source plugin communicating with LightCam via local shared memory / D3D11 shared texture (strictly keeping `libobs` out of proprietary LightCam binaries), plus Windows 11 (Build 22000+) Media Foundation Virtual Camera.

## 7. Third-Party Licensing Architecture Compliance

- **Qt 6:** Dynamically linked LGPLv3 modules only (no GPL-only Qt add-ons); LGPLv3 notices and relinking compliance maintained.
- **FFmpeg:** LGPL v2.1+ shared DLL build compiled strictly **without** `--enable-gpl` and `--enable-nonfree`; exact configure flags and matching source package preserved.
- **scrcpy:** Apache-2.0 official binary used only as an external process in Phase 1; license/notice preserved.
- **OBS Studio:** GPLv2 respected via Window Capture or isolated GPLv2 external plugin; never linked into LightCam core binaries.
- **libusb / WinUSB:** Dynamically linked LGPL v2.1 `libusb` if used for experimental AOA; zero silent driver installation.
