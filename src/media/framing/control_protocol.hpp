#pragma once

#include "media/framing/packet_protocol.hpp"

#include <cstdint>
#include <vector>

namespace lightcam::media {

// Bidirectional control messages sent over LCMP v1 PacketType::Control.
enum class ControlCommand : uint16_t {
    SetBitrate      = 1, // payload: uint32_t bitrate_bps
    RequestKeyframe = 2, // payload: empty
    StopStream      = 3, // payload: empty
    SetProfile      = 4, // payload: uint16_t width, uint16_t height, uint16_t fps, uint8_t codec
    ReceiverReady   = 5, // Windows -> Android: receiver transport connected and ready for StreamConfig
    StreamConfigAck = 6  // Windows -> Android: StreamConfig accepted/negotiated; video/audio may start
};

struct ControlMessage {
    ControlCommand command = ControlCommand::RequestKeyframe;
    uint32_t bitrate_bps = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t fps = 0;
    PacketCodecId codec = PacketCodecId::H264;
};

inline MediaPacket make_control_packet(const ControlMessage& msg, uint64_t seq, uint64_t ts_us) {
    std::vector<uint8_t> payload;
    payload.push_back(static_cast<uint8_t>(static_cast<uint16_t>(msg.command) & 0xFFU));
    payload.push_back(static_cast<uint8_t>((static_cast<uint16_t>(msg.command) >> 8) & 0xFFU));

    if (msg.command == ControlCommand::SetBitrate) {
        for (int i = 0; i < 4; ++i) payload.push_back(static_cast<uint8_t>((msg.bitrate_bps >> (i * 8)) & 0xFFU));
    } else if (msg.command == ControlCommand::SetProfile) {
        payload.push_back(static_cast<uint8_t>(msg.width & 0xFFU));
        payload.push_back(static_cast<uint8_t>((msg.width >> 8) & 0xFFU));
        payload.push_back(static_cast<uint8_t>(msg.height & 0xFFU));
        payload.push_back(static_cast<uint8_t>((msg.height >> 8) & 0xFFU));
        payload.push_back(static_cast<uint8_t>(msg.fps & 0xFFU));
        payload.push_back(static_cast<uint8_t>((msg.fps >> 8) & 0xFFU));
        payload.push_back(static_cast<uint8_t>(msg.codec));
    }

    MediaPacket pkt;
    pkt.header.type = PacketType::Control;
    pkt.header.stream_id = 0;
    pkt.header.sequence_number = seq;
    pkt.header.monotonic_timestamp_us = ts_us;
    pkt.header.flags = FlagHasChecksum;
    pkt.payload = make_immutable_buffer(std::move(payload));
    return pkt;
}

inline bool parse_control_packet(const MediaPacket& pkt, ControlMessage& out_msg) {
    if (pkt.header.type != PacketType::Control || !pkt.payload || pkt.payload->size() < 2) {
        return false;
    }
    const auto& d = *pkt.payload;
    const uint16_t cmd = static_cast<uint16_t>(d[0]) | (static_cast<uint16_t>(d[1]) << 8);
    out_msg.command = static_cast<ControlCommand>(cmd);
    if (out_msg.command == ControlCommand::SetBitrate) {
        if (d.size() < 6) return false;
        out_msg.bitrate_bps = static_cast<uint32_t>(d[2]) |
                              (static_cast<uint32_t>(d[3]) << 8) |
                              (static_cast<uint32_t>(d[4]) << 16) |
                              (static_cast<uint32_t>(d[5]) << 24);
        return true;
    }
    if (out_msg.command == ControlCommand::SetProfile) {
        if (d.size() < 9) return false;
        out_msg.width = static_cast<uint16_t>(d[2]) | (static_cast<uint16_t>(d[3]) << 8);
        out_msg.height = static_cast<uint16_t>(d[4]) | (static_cast<uint16_t>(d[5]) << 8);
        out_msg.fps = static_cast<uint16_t>(d[6]) | (static_cast<uint16_t>(d[7]) << 8);
        out_msg.codec = static_cast<PacketCodecId>(d[8]);
        return true;
    }
    return out_msg.command == ControlCommand::RequestKeyframe ||
           out_msg.command == ControlCommand::StopStream ||
           out_msg.command == ControlCommand::ReceiverReady ||
           out_msg.command == ControlCommand::StreamConfigAck;
}

} // namespace lightcam::media
