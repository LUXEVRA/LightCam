// ============================================================================
// Cross-Language LCMP v1 & LCMP v1.1 Golden-Vector Compatibility Test
// Exact byte-for-byte wire vectors shared between Kotlin (LcmpProtocolTest.kt)
// and C++20 (PacketStreamParser + deserialize_stream_config_v11).
// ============================================================================

#include "test_check.hpp"

#include "media/framing/control_protocol.hpp"
#include "media/framing/packet_protocol.hpp"
#include "media/framing/stream_config.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

using namespace lightcam::media;

int main() {
    // 1. Golden Vector: LCMP v1 Video Packet
    // type=1 (Video), flags=0x0015 (Keyframe|HasChecksum|BT709), stream_id=1,
    // seq=42, ts=123456, codec=1 (H264), orient=0, w=2560, h=1440, payload={00,00,00,01,65}
    MediaPacket pkt;
    pkt.header.type = PacketType::Video;
    pkt.header.flags = FlagKeyframe | FlagHasChecksum | FlagColorBT709;
    pkt.header.stream_id = 1;
    pkt.header.sequence_number = 42;
    pkt.header.monotonic_timestamp_us = 123456;
    pkt.header.codec = PacketCodecId::H264;
    pkt.header.orientation = 0;
    pkt.header.frame_width = 2560;
    pkt.header.frame_height = 1440;
    pkt.payload = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x65});

    std::vector<uint8_t> wire;
    LIGHTCAM_CHECK(serialize_packet(pkt, wire));
    LIGHTCAM_CHECK(wire.size() == 53);

    // Verify exact little-endian header bytes matching Kotlin ByteBuffer(LITTLE_ENDIAN)
    const std::vector<uint8_t> expected_prefix = {
        0x50, 0x4D, 0x43, 0x4C, // magic "LCMP" LE (0x4C434D50)
        0x01, 0x00,             // version 1
        0x01, 0x00,             // type 1 (Video)
        0x30, 0x00,             // header_size 48
        0x15, 0x00,             // flags 0x0015
        0x05, 0x00, 0x00, 0x00, // payload_size 5
        0x01, 0x00, 0x00, 0x00, // stream_id 1
        0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // seq 42
        0x40, 0xE2, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, // ts 123456
        0x01, 0x00,             // codec H264, orient 0
        0x00, 0x0A,             // width 2560 (0x0A00)
        0xA0, 0x05,             // height 1440 (0x05A0)
        0x00, 0x00              // reserved
    };
    for (size_t i = 0; i < expected_prefix.size(); ++i) {
        LIGHTCAM_CHECK(wire[i] == expected_prefix[i]);
    }

    // Round-trip deserialize
    MediaPacket decoded;
    LIGHTCAM_CHECK(deserialize_single_packet(wire.data(), wire.size(), decoded) == ParseError::None);
    LIGHTCAM_CHECK(decoded.header.sequence_number == 42);
    LIGHTCAM_CHECK(decoded.header.frame_width == 2560 && decoded.header.frame_height == 1440);

    // 2. Golden Vector: LCMP v1.1 StreamConfig ("LCSC" LE = 0x43,0x53,0x43,0x4C; ver 0x0101 = 0x01,0x01)
    StreamConfigV11 sc;
    sc.device_id = "M17";
    sc.video_codec = PacketCodecId::H264;
    sc.physical_width = 1080;
    sc.physical_height = 2340;
    sc.encoded_width = 1920;
    sc.encoded_height = 1080;
    sc.fps = 60;
    sc.bitrate_bps = 16000000;
    sc.codec_init_data = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x67});

    std::vector<uint8_t> sc_bytes;
    LIGHTCAM_CHECK(serialize_stream_config_v11(sc, sc_bytes));
    LIGHTCAM_CHECK(sc_bytes[0] == 0x43 && sc_bytes[1] == 0x53 && sc_bytes[2] == 0x43 && sc_bytes[3] == 0x4C);
    LIGHTCAM_CHECK(sc_bytes[4] == 0x01 && sc_bytes[5] == 0x01);
    LIGHTCAM_CHECK(sc_bytes[6] == 0x03 && sc_bytes[7] == 0x00); // device_id len = 3
    LIGHTCAM_CHECK(sc_bytes[8] == 'M' && sc_bytes[9] == '1' && sc_bytes[10] == '7');

    // 3. Bidirectional Control Packet Round-Trip (SetBitrate)
    ControlMessage ctrl;
    ctrl.command = ControlCommand::SetBitrate;
    ctrl.bitrate_bps = 24000000;
    const auto cpkt = make_control_packet(ctrl, 5, 99999);
    ControlMessage parsed_ctrl;
    LIGHTCAM_CHECK(parse_control_packet(cpkt, parsed_ctrl));
    LIGHTCAM_CHECK(parsed_ctrl.command == ControlCommand::SetBitrate);
    LIGHTCAM_CHECK(parsed_ctrl.bitrate_bps == 24000000);

    std::cout << "[PASS] Cross-language LCMP v1, LCMP v1.1 StreamConfig, and Control golden-vector tests passed.\n";
    return 0;
}
