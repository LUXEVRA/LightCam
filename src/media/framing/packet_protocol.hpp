#pragma once

#include "core/hardware_capabilities.hpp"
#include "core/quality_profile.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace lightcam::media {

// Immutable reference-counted payload buffer shared zero-copy across
// preview and recording branches without duplicating encoded video/audio bytes.
using SharedImmutableBuffer = std::shared_ptr<const std::vector<uint8_t>>;

inline SharedImmutableBuffer make_immutable_buffer(std::vector<uint8_t>&& bytes) {
    return std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
}

constexpr uint32_t kPacketMagic = 0x4C434D50U; // "LCMP" (LightCam Media Packet)
constexpr uint16_t kProtocolVersionV1 = 1U;
constexpr uint16_t kPacketHeaderSizeV1 = 48U;
constexpr uint32_t kDefaultMaxPayloadBytes = 16U * 1024U * 1024U; // 16 MiB cap (supports 4K60 keyframes safely)

enum class PacketType : uint16_t {
    Video        = 1,
    Audio        = 2,
    Control      = 3,
    DeviceInfo   = 4,
    StreamConfig = 5,
    Diagnostics  = 6
};

enum PacketFlags : uint16_t {
    FlagNone          = 0x0000,
    FlagKeyframe      = 0x0001,
    FlagCodecConfig   = 0x0002,
    FlagHasChecksum   = 0x0004,
    FlagEndOfStream   = 0x0008,
    FlagColorBT709     = 0x0010,
    FlagEncryptedLink  = 0x0020, // Informational wire hint ONLY; never treated as proof of TLS security
    FlagColorFullRange = 0x0040  // 1 = Full range (0..255), 0 = Limited range (16..235)
};

enum class PacketCodecId : uint8_t {
    Unknown = 0,
    H264    = 1,
    HEVC    = 2,
    AV1     = 3,
    Opus    = 10,
    AAC     = 11,
    PCM     = 12
};

struct PacketHeader {
    uint32_t magic = kPacketMagic;
    uint16_t version = kProtocolVersionV1;
    PacketType type = PacketType::Video;
    uint16_t header_size = kPacketHeaderSizeV1;
    uint16_t flags = FlagNone;
    uint32_t payload_size = 0;
    uint32_t stream_id = 0;
    uint64_t sequence_number = 0;
    uint64_t monotonic_timestamp_us = 0;
    PacketCodecId codec = PacketCodecId::Unknown;
    uint8_t orientation = 0; // 0 = Landscape, 1 = Portrait
    uint16_t frame_width = 0;
    uint16_t frame_height = 0;
    uint16_t reserved = 0;
    uint32_t checksum_crc32 = 0; // Valid when (flags & FlagHasChecksum) != 0

    bool is_keyframe() const { return (flags & FlagKeyframe) != 0; }
    bool has_checksum() const { return (flags & FlagHasChecksum) != 0; }
};

struct MediaPacket {
    PacketHeader header;
    SharedImmutableBuffer payload; // Immutable shared ownership
};

enum class ParseError {
    None,
    InvalidMagic,
    UnsupportedVersion,
    InvalidHeaderSize,
    PayloadTooLarge,
    IntegerOverflow,
    ChecksumMismatch,
    MalformedHeader
};

inline std::string to_string(ParseError err) {
    switch (err) {
        case ParseError::None:               return "None";
        case ParseError::InvalidMagic:       return "InvalidMagic";
        case ParseError::UnsupportedVersion: return "UnsupportedVersion";
        case ParseError::InvalidHeaderSize:  return "InvalidHeaderSize";
        case ParseError::PayloadTooLarge:    return "PayloadTooLarge";
        case ParseError::IntegerOverflow:    return "IntegerOverflow";
        case ParseError::ChecksumMismatch:   return "ChecksumMismatch";
        case ParseError::MalformedHeader:    return "MalformedHeader";
    }
    return "MalformedHeader";
}

struct ParserConfig {
    uint32_t max_payload_bytes = kDefaultMaxPayloadBytes;
    uint32_t max_buffer_bytes = kDefaultMaxPayloadBytes + 64U * 1024U;
    bool verify_checksum_when_present = true;
};

struct ParseResult {
    bool ok = true;
    ParseError error = ParseError::None;
    std::string error_detail;
    std::vector<MediaPacket> packets;
    uint64_t sequence_discontinuities = 0;
};

// Standard IEEE 802.3 CRC32 for optional packet payload integrity verification.
uint32_t compute_crc32(const uint8_t* data, size_t size);

// Serializes a MediaPacket into a little-endian wire byte vector.
bool serialize_packet(
    const MediaPacket& packet,
    std::vector<uint8_t>& out_bytes,
    uint32_t max_payload_bytes = kDefaultMaxPayloadBytes);

// Deserializes a single complete packet from a contiguous buffer.
ParseError deserialize_single_packet(
    const uint8_t* data,
    size_t size,
    MediaPacket& out_packet,
    uint32_t max_payload_bytes = kDefaultMaxPayloadBytes);

// Incremental stream parser supporting partial packets, multi-packet buffers,
// bounded internal staging, overflow protection, and INDEPENDENT per-stream_id sequence tracking.
class PacketStreamParser {
public:
    explicit PacketStreamParser(ParserConfig config = {});

    ParseResult feed(const uint8_t* data, size_t size);
    void reset();
    size_t buffered_bytes() const { return buffer_.size(); }
    size_t tracked_stream_count() const { return last_seq_by_stream_.size(); }

private:
    ParserConfig config_;
    std::vector<uint8_t> buffer_;
    std::unordered_map<uint32_t, uint64_t> last_seq_by_stream_;
};

// Secure transport integration point (standard TLS; never custom crypto).
class ISecureTransportChannel {
public:
    virtual ~ISecureTransportChannel() = default;
    virtual bool is_encrypted() const = 0;
    virtual std::string cipher_suite() const = 0;
    virtual int64_t read_bytes(uint8_t* dst, size_t max_len) = 0;
    virtual int64_t write_bytes(const uint8_t* src, size_t len) = 0;
};

} // namespace lightcam::media
