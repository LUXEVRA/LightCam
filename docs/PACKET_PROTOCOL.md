# LightCam Media Packet Protocol Specification (LCMP v1)

**Document:** `docs/PACKET_PROTOCOL.md`  
**Implementation:** `src/media/framing/packet_protocol.hpp`, `src/media/framing/packet_protocol.cpp`  
**Date:** 6 December 2026

## 1. Wire Header Layout (48 Bytes, Little-Endian)

| Offset | Size (B) | Field | Description |
|---|---|---|---|
| `0` | 4 | `magic` | Fixed protocol magic `0x4C434D50` (`"LCMP"`) |
| `4` | 2 | `version` | Protocol version (`1` for v1) |
| `6` | 2 | `type` | `1`=Video, `2`=Audio, `3`=Control, `4`=DeviceInfo, `5`=StreamConfig, `6`=Diagnostics |
| `8` | 2 | `header_size` | Header length in bytes (`48` for v1; validated $\ge 48$ and $\le 1024$) |
| `10` | 2 | `flags` | Bitmask: `0x01` Keyframe, `0x02` CodecConfig, `0x04` HasChecksum, `0x08` EOS, `0x10` BT.709, `0x20` EncryptedLink |
| `12` | 4 | `payload_size` | Payload byte length (strictly capped by `max_payload_bytes`, default 16 MiB) |
| `16` | 4 | `stream_id` | Logical stream identifier |
| `20` | 8 | `sequence_number` | Monotonic per-stream sequence counter (discontinuities tracked) |
| `28` | 8 | `monotonic_timestamp_us` | Capture/presentation timestamp in microseconds |
| `36` | 1 | `codec` | `1`=H.264, `2`=HEVC, `3`=AV1, `10`=Opus, `11`=AAC, `12`=PCM |
| `37` | 1 | `orientation` | `0`=Landscape, `1`=Portrait |
| `38` | 2 | `frame_width` | Video frame width in pixels (supports 1080p, 1440p, 4K, 8K) |
| `40` | 2 | `frame_height` | Video frame height in pixels |
| `42` | 2 | `reserved` | Reserved for forward-compatible header extensions |
| `44` | 4 | `checksum_crc32` | IEEE 802.3 CRC32 over payload bytes when `FlagHasChecksum` is set |

## 2. Safety, Versioning & Compatibility Rules

- **Version validation:** Unknown versions are rejected immediately with `ParseError::UnsupportedVersion`. Forward-compatible v1 minor extensions may increase `header_size` while keeping offsets `0..47` immutable.
- **Unbounded allocation protection:** `PacketStreamParser` validates `payload_size <= max_payload_bytes` and checks `uint64_t` addition for integer overflow **before** allocating payload memory.
- **Incremental parsing:** Handles arbitrary chunk boundaries (down to 1-byte reads) and multiple packets in a single buffer without losing alignment.
- **Transport security:** LightCam never implements custom cryptography. Wireless links wrap the framed stream inside standard TLS via `ISecureTransportChannel`.
