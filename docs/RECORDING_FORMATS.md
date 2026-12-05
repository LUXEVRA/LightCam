# LightCam Recording Formats & LCMP v1 Packet Metadata Compatibility Report

**Document:** `docs/RECORDING_FORMATS.md`  
**Milestone:** Milestone 4 — Pre-Muxing Metadata Audit  
**Date:** 6 December 2026

## 1. Container Targets & Licensing

- **Target containers:** MP4 (`.mp4`) and Matroska (`.mkv`) via encoded-stream passthrough muxing (`IRecordingMuxer`).
- **FFmpeg licensing rule:** Production `libavformat` muxing must use a dynamically linked **LGPL v2.1+** FFmpeg build compiled without `--enable-gpl` and `--enable-nonfree`, with matching source and notices distributed.
- **No fake files:** Until a production muxer backend is linked, `MockContainerMuxer` validates metadata and packet ordering in memory without writing invalid `.mp4`/`.mkv` files.

## 2. LCMP v1 Packet Metadata Compatibility Audit

Before implementing real MP4/MKV stream-copy muxing, `LCMP v1` (`48-byte` fixed header) was audited against container requirements:

| Required Muxing Metadata | Present in LCMP v1? | Current Mechanism / Gap Analysis |
|---|---|---|
| Codec identification (`H.264`/`HEVC`/`AV1`/`Opus`/`AAC`) | **Yes** | `header.codec` (`PacketCodecId`) |
| Video dimensions & orientation | **Yes** | `header.frame_width`, `header.frame_height`, `header.orientation` |
| Keyframe indicator | **Yes** | `FlagKeyframe` (`0x0001`) |
| Codec initialization data (SPS/PPS/VPS) | **Yes** | `PacketType::Video` with `FlagCodecConfig` (`0x0002`) |
| Presentation timestamp (PTS) | **Yes** | `header.monotonic_timestamp_us` (microseconds) |
| **Decode timestamp (DTS)** (required if B-frames enabled) | **GAP** | Absent from 48-byte fixed header; low-latency no-B-frame streams have `DTS == PTS`, but B-frame streams require explicit DTS |
| **Explicit sample / frame duration** | **GAP** | Absent from fixed header; must be inferred from PTS delta or carried in extended metadata |
| **Explicit rational time base (`num/den`)** | **GAP** | Implicit `1/1000000` (us); non-integer rates (29.97/59.94) benefit from explicit `StreamConfig` timebase |
| **Audio sample rate & channel count** | **GAP** | Absent from 48-byte header; must be delivered in `PacketType::StreamConfig` payload before muxer `open()` |

## 3. Proposed Backward-Compatible Extension (`LCMP v1.1` / `StreamConfig`)

Preserving full LCMP v1 wire compatibility (`header.version == 1`):
1. **Use `PacketType::StreamConfig` (already defined in v1):** Send a structured binary/TLV stream descriptor at session start carrying `timebase_num`, `timebase_den`, `default_frame_duration_us`, `audio_sample_rate_hz`, `audio_channels`, `has_b_frames`, and `SPS/PPS/VPS` extradata.
2. **Optional extended header (`header_size == 64`):** Since LCMP v1 already parses `header_size >= 48 && header_size <= 1024`, a backward-compatible v1.1 extension can append `dts_offset_us` (`int64_t`) and `duration_us` (`uint64_t`) at bytes `48..63` without breaking v1 parsers.
