# LCMP v1.1 Backward-Compatible StreamConfig Specification

**Document:** `docs/LCMP_V11_STREAM_CONFIG.md`  
**Implementations:** `src/media/framing/stream_config.hpp/.cpp` (C++20) & `LcmpProtocol.kt` (Kotlin)  
**Date:** 6 December 2026

## 1. Wire Compatibility

LCMP v1.1 `StreamConfig` is carried inside existing `LCMP v1` `PacketType::StreamConfig` (`type = 5`) packets, preserving 100% LCMP v1 48-byte header compatibility.

## 2. Binary Payload Layout (Little-Endian)

- Magic `0x4C435343` (`"LCSC"`), schema version `0x0101` (v1.1).
- `device_id` (length-prefixed, strictly bounded `1..128` bytes).
- 6 single-byte descriptors: `video_codec`, `pixel_format`, `color_space`, `color_range`, `orientation`, `audio_codec`.
- Fixed numeric metadata: `codec_profile`, `codec_level`, `physical_width`, `physical_height`, `encoded_width`, `encoded_height`, `fps`, `bitrate_bps`, `timebase_num`, `timebase_den`, `frame_duration_us`, `audio_sample_rate_hz`, `audio_channels`, `audio_frame_duration_us`, `supported_capabilities`.
- `codec_init_data` (SPS/PPS/VPS extradata, strictly capped at `64 KiB` to prevent unbounded allocation).

## 3. Negotiation Behavior

When Android offers a codec or resolution that Windows cannot decode (e.g., HEVC 4K60 offered to a GT 710 H.264-only PC), `negotiate_stream_config()` deterministically renegotiates to the highest mutually supported H.264 resolution/FPS and tags `ResolutionClassification` (`Native`, `Downscaled`, or `Upscaled (Non-Native Detail)`) honestly.
