#include "packet_protocol.hpp"

#include <cstring>
#include <limits>

namespace lightcam::media {
namespace {

void write_u16_le(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFU);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

void write_u32_le(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFU);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

void write_u64_le(uint8_t* dst, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        dst[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFU);
    }
}

uint16_t read_u16_le(const uint8_t* src) {
    return static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
}

uint32_t read_u32_le(const uint8_t* src) {
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8) |
           (static_cast<uint32_t>(src[2]) << 16) |
           (static_cast<uint32_t>(src[3]) << 24);
}

uint64_t read_u64_le(const uint8_t* src) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= (static_cast<uint64_t>(src[i]) << (i * 8));
    }
    return v;
}

bool is_valid_packet_type(uint16_t raw) {
    return raw >= static_cast<uint16_t>(PacketType::Video) &&
           raw <= static_cast<uint16_t>(PacketType::Diagnostics);
}

ParseError parse_header(const uint8_t* src, PacketHeader& h, uint32_t max_payload_bytes) {
    h.magic = read_u32_le(src + 0);
    if (h.magic != kPacketMagic) {
        return ParseError::InvalidMagic;
    }
    h.version = read_u16_le(src + 4);
    if (h.version != kProtocolVersionV1) {
        return ParseError::UnsupportedVersion;
    }
    const uint16_t raw_type = read_u16_le(src + 6);
    if (!is_valid_packet_type(raw_type)) {
        return ParseError::MalformedHeader;
    }
    h.type = static_cast<PacketType>(raw_type);
    h.header_size = read_u16_le(src + 8);
    if (h.header_size < kPacketHeaderSizeV1 || h.header_size > 1024U) {
        return ParseError::InvalidHeaderSize;
    }
    h.flags = read_u16_le(src + 10);
    h.payload_size = read_u32_le(src + 12);
    if (h.payload_size > max_payload_bytes) {
        return ParseError::PayloadTooLarge;
    }
    h.stream_id = read_u32_le(src + 16);
    h.sequence_number = read_u64_le(src + 20);
    h.monotonic_timestamp_us = read_u64_le(src + 28);
    h.codec = static_cast<PacketCodecId>(src[36]);
    h.orientation = src[37];
    h.frame_width = read_u16_le(src + 38);
    h.frame_height = read_u16_le(src + 40);
    h.reserved = read_u16_le(src + 42);
    h.checksum_crc32 = read_u32_le(src + 44);
    return ParseError::None;
}

} // namespace

uint32_t compute_crc32(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < size; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1U));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

bool serialize_packet(
    const MediaPacket& packet,
    std::vector<uint8_t>& out_bytes,
    uint32_t max_payload_bytes) {

    const size_t payload_sz = packet.payload ? packet.payload->size() : 0U;
    if (payload_sz > max_payload_bytes || payload_sz > std::numeric_limits<uint32_t>::max()) {
        return false;
    }

    const uint64_t total_u64 = static_cast<uint64_t>(kPacketHeaderSizeV1) + static_cast<uint64_t>(payload_sz);
    if (total_u64 > std::numeric_limits<size_t>::max()) {
        return false;
    }

    PacketHeader h = packet.header;
    h.magic = kPacketMagic;
    h.version = kProtocolVersionV1;
    h.header_size = kPacketHeaderSizeV1;
    h.payload_size = static_cast<uint32_t>(payload_sz);
    if (h.has_checksum() && payload_sz > 0) {
        h.checksum_crc32 = compute_crc32(packet.payload->data(), payload_sz);
    } else if (h.has_checksum()) {
        h.checksum_crc32 = compute_crc32(nullptr, 0);
    }

    out_bytes.resize(static_cast<size_t>(total_u64));
    uint8_t* dst = out_bytes.data();

    write_u32_le(dst + 0, h.magic);
    write_u16_le(dst + 4, h.version);
    write_u16_le(dst + 6, static_cast<uint16_t>(h.type));
    write_u16_le(dst + 8, h.header_size);
    write_u16_le(dst + 10, h.flags);
    write_u32_le(dst + 12, h.payload_size);
    write_u32_le(dst + 16, h.stream_id);
    write_u64_le(dst + 20, h.sequence_number);
    write_u64_le(dst + 28, h.monotonic_timestamp_us);
    dst[36] = static_cast<uint8_t>(h.codec);
    dst[37] = h.orientation;
    write_u16_le(dst + 38, h.frame_width);
    write_u16_le(dst + 40, h.frame_height);
    write_u16_le(dst + 42, h.reserved);
    write_u32_le(dst + 44, h.checksum_crc32);

    if (payload_sz > 0) {
        std::memcpy(dst + kPacketHeaderSizeV1, packet.payload->data(), payload_sz);
    }
    return true;
}

ParseError deserialize_single_packet(
    const uint8_t* data,
    size_t size,
    MediaPacket& out_packet,
    uint32_t max_payload_bytes) {

    if (data == nullptr || size < kPacketHeaderSizeV1) {
        return ParseError::MalformedHeader;
    }

    PacketHeader h;
    const ParseError herr = parse_header(data, h, max_payload_bytes);
    if (herr != ParseError::None) {
        return herr;
    }

    const uint64_t total_u64 = static_cast<uint64_t>(h.header_size) + static_cast<uint64_t>(h.payload_size);
    if (total_u64 < h.header_size || total_u64 > std::numeric_limits<size_t>::max()) {
        return ParseError::IntegerOverflow;
    }
    if (size < static_cast<size_t>(total_u64)) {
        return ParseError::MalformedHeader;
    }

    const uint8_t* payload_ptr = data + h.header_size;
    if (h.has_checksum()) {
        const uint32_t calc = compute_crc32(payload_ptr, h.payload_size);
        if (calc != h.checksum_crc32) {
            return ParseError::ChecksumMismatch;
        }
    }

    std::vector<uint8_t> payload_vec(payload_ptr, payload_ptr + h.payload_size);
    out_packet.header = h;
    out_packet.payload = make_immutable_buffer(std::move(payload_vec));
    return ParseError::None;
}

PacketStreamParser::PacketStreamParser(ParserConfig config)
    : config_(config) {}

void PacketStreamParser::reset() {
    buffer_.clear();
    last_seq_by_stream_.clear();
}

ParseResult PacketStreamParser::feed(const uint8_t* data, size_t size) {
    ParseResult res;
    if (size == 0) {
        return res;
    }
    if (data == nullptr) {
        res.ok = false;
        res.error = ParseError::MalformedHeader;
        res.error_detail = "Null input buffer passed to PacketStreamParser::feed.";
        return res;
    }

    if (size > config_.max_buffer_bytes || buffer_.size() > config_.max_buffer_bytes - size) {
        res.ok = false;
        res.error = ParseError::PayloadTooLarge;
        res.error_detail = "Incoming stream chunk exceeds bounded parser buffer capacity.";
        buffer_.clear();
        return res;
    }

    buffer_.insert(buffer_.end(), data, data + size);

    size_t offset = 0;
    while (buffer_.size() - offset >= kPacketHeaderSizeV1) {
        PacketHeader h;
        const ParseError herr = parse_header(buffer_.data() + offset, h, config_.max_payload_bytes);
        if (herr != ParseError::None) {
            res.ok = false;
            res.error = herr;
            res.error_detail = "Header validation failed: " + to_string(herr);
            buffer_.clear();
            return res;
        }

        const uint64_t total_u64 = static_cast<uint64_t>(h.header_size) + static_cast<uint64_t>(h.payload_size);
        if (total_u64 < h.header_size || total_u64 > config_.max_buffer_bytes) {
            res.ok = false;
            res.error = ParseError::IntegerOverflow;
            res.error_detail = "Declared packet total size exceeds safe bounds.";
            buffer_.clear();
            return res;
        }

        const size_t total_sz = static_cast<size_t>(total_u64);
        if (buffer_.size() - offset < total_sz) {
            break;
        }

        const uint8_t* payload_ptr = buffer_.data() + offset + h.header_size;
        if (config_.verify_checksum_when_present && h.has_checksum()) {
            const uint32_t calc = compute_crc32(payload_ptr, h.payload_size);
            if (calc != h.checksum_crc32) {
                res.ok = false;
                res.error = ParseError::ChecksumMismatch;
                res.error_detail = "CRC32 mismatch on stream " + std::to_string(h.stream_id) +
                                   " seq " + std::to_string(h.sequence_number);
                buffer_.clear();
                return res;
            }
        }

        // Independent per-stream_id sequence tracking with uint64_t overflow protection (Milestone 4.1).
        auto it = last_seq_by_stream_.find(h.stream_id);
        if (it != last_seq_by_stream_.end()) {
            const bool is_next = (it->second < std::numeric_limits<uint64_t>::max())
                ? (h.sequence_number == it->second + 1U)
                : (h.sequence_number == 0U);
            if (!is_next) {
                ++res.sequence_discontinuities;
            }
            it->second = h.sequence_number;
        } else {
            // Bound stream table size against malicious stream_id flooding.
            if (last_seq_by_stream_.size() < 256U) {
                last_seq_by_stream_.emplace(h.stream_id, h.sequence_number);
            }
        }

        std::vector<uint8_t> payload_vec(payload_ptr, payload_ptr + h.payload_size);
        MediaPacket pkt;
        pkt.header = h;
        pkt.payload = make_immutable_buffer(std::move(payload_vec));
        res.packets.push_back(std::move(pkt));

        offset += total_sz;
    }

    if (offset > 0) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(offset));
    }
    return res;
}

} // namespace lightcam::media
