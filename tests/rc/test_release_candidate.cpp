#include "test_check.hpp"

#include "desktop/app_controller.hpp"
#include "integration/android_windows_session.hpp"
#include "media/audio/win_wasapi_playback.hpp"
#include "media/framing/control_protocol.hpp"
#include "media/framing/packet_protocol.hpp"
#include "obs/obs_creator_tools.hpp"
#include "recording/mkv_passthrough_muxer.hpp"
#include "transport/lan_discovery.hpp"
#include "transport/wireless_transport.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

using namespace lightcam::core;
using namespace lightcam::media;
using namespace lightcam::transport;
using namespace lightcam::recording;
using namespace lightcam::obs;
using namespace lightcam::desktop;
using namespace lightcam::integration;
using namespace lightcam::quality;

namespace {

class MockRcAdb final : public IAdbProcessRunner {
public:
    ProcessResult run(const std::string&, const std::vector<std::string>& args) override {
        if (!args.empty() && args[0] == "version") return {true, 0, "Android Debug Bridge version 1.0.41\n"};
        if (args.size() >= 2 && args[0] == "devices") return {true, 0, "List of devices attached\nM17_RC device model:SM_M176B\n"};
        return {true, 0, ""};
    }
};

class MockRcSocket final : public IStreamSocket {
public:
    bool open_ = false;
    bool connect_loopback(uint16_t) override { open_ = true; return true; }
    void close() override { open_ = false; }
    bool is_open() const override { return open_; }
    int64_t send_bytes(const uint8_t*, size_t l) override { return static_cast<int64_t>(l); }
    int64_t recv_bytes(uint8_t*, size_t) override { return 0; }
};

class LoopbackHandshakeTransport final : public ITransportAdapter {
public:
    std::vector<MediaPacket> inbound;
    std::vector<MediaPacket> outbound;
    TransportConnectionState state_ = TransportConnectionState::Connected;

    TransportMode mode() const override { return TransportMode::UsbAdb; }
    TransportConnectionState state() const override { return state_; }
    TransportSecurityStatus security_status() const override { return TransportSecurityStatus{}; }
    std::vector<DiscoveredEndpoint> discover_endpoints() override { return {}; }
    TransportStatus connect(const std::string&) override { state_ = TransportConnectionState::Connected; return {true, ""}; }
    TransportStatus reconnect() override { state_ = TransportConnectionState::Connected; return {true, ""}; }
    void disconnect() override { state_ = TransportConnectionState::Disconnected; }
    TransportStatus send_packet(const MediaPacket& packet) override {
        outbound.push_back(packet);
        return {true, ""};
    }
    std::vector<MediaPacket> poll_receive_packets() override {
        auto out = std::move(inbound);
        inbound.clear();
        return out;
    }
    TransportDiagnosticsSnapshot diagnostics() const override { return {}; }
};

class StubDecoder final : public IVideoDecoder {
public:
    DecoderBackendType backend_type() const override { return DecoderBackendType::SoftwareFallback; }
    CapabilityState capability_state() const override { return CapabilityState::Detected; }
    std::vector<VideoCodec> supported_codecs() const override { return {VideoCodec::H264}; }
    MediaStatus initialize(const DecoderInitConfig&) override { return {true, ""}; }
    bool negotiate_codec(VideoCodec c, uint32_t, uint32_t) const override { return c == VideoCodec::H264; }
    MediaStatus submit_packet(const MediaPacket&) override { return {true, ""}; }
    std::optional<DecodedVideoFrame> retrieve_frame() override { return std::nullopt; }
    void flush() override {}
    void shutdown() override {}
    DecoderTelemetry telemetry() const override { return {}; }
};

class StubRenderer final : public IVideoRenderer {
public:
    RendererBackendType backend_type() const override { return RendererBackendType{}; }
    CapabilityState capability_state() const override { return CapabilityState::Detected; }
    bool supports_zero_copy_gpu_surfaces() const override { return false; }
    MediaStatus initialize(const RendererInitConfig&) override { return {true, ""}; }
    MediaStatus resize_surface(uint32_t, uint32_t) override { return {true, ""}; }
    MediaStatus render_frame(const DecodedVideoFrame&) override { return {true, ""}; }
    void shutdown() override {}
    RendererTelemetry telemetry() const override { return {}; }
};

void test_01_real_mkv_muxer_and_bmp_screenshot() {
    RecordingMetadata meta;
    meta.container = RecordingContainer::MKV;
    meta.output_path = "rc_test_capture.mkv";
    meta.video_codec = PacketCodecId::H264;
    meta.width = 1920;
    meta.height = 1080;
    // Minimal Annex-B SPS + PPS so AVCDecoderConfigurationRecord is emitted
    meta.video_codec_config = make_immutable_buffer({
        0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E, 0x9A,
        0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80
    });

    MkvPassthroughMuxer mux;
    LIGHTCAM_CHECK(mux.is_production_backend());
    LIGHTCAM_CHECK(mux.open(meta).ok);

    for (uint64_t s = 1; s <= 5; ++s) {
        MediaPacket p;
        p.header.type = PacketType::Video;
        p.header.stream_id = 1;
        p.header.sequence_number = s;
        p.header.monotonic_timestamp_us = s * 16667ULL;
        p.header.codec = PacketCodecId::H264;
        p.header.frame_width = 1920;
        p.header.frame_height = 1080;
        p.header.flags = (s == 1) ? FlagKeyframe : FlagNone;
        p.payload = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x21});
        LIGHTCAM_CHECK(mux.write_packet(p).ok);
    }
    LIGHTCAM_CHECK(mux.finalize().ok);
    LIGHTCAM_CHECK(mux.packets_written() == 5);
    LIGHTCAM_CHECK(mux.bytes_written() > 100);

    // Verify EBML magic 0x1A 0x45 0xDF 0xA3 in written file
    {
        std::ifstream in("rc_test_capture.mkv", std::ios::binary);
        uint8_t magic[4] = {};
        in.read(reinterpret_cast<char*>(magic), 4);
        LIGHTCAM_CHECK(magic[0] == 0x1A && magic[1] == 0x45 && magic[2] == 0xDF && magic[3] == 0xA3);
    }

    // Real BMP screenshot
    std::vector<uint8_t> rgb(32 * 32 * 3, 128);
    LIGHTCAM_CHECK(save_screenshot_bmp("rc_test_shot.bmp", 32, 32, rgb.data()));
    {
        std::ifstream bmp("rc_test_shot.bmp", std::ios::binary);
        char bm[2] = {};
        bmp.read(bm, 2);
        LIGHTCAM_CHECK(bm[0] == 'B' && bm[1] == 'M');
    }
    std::remove("rc_test_capture.mkv");
    std::remove("rc_test_shot.bmp");
}

void test_02_lan_discovery_and_audio_sync() {
    const std::string fp = "SHA256:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
    const auto wire = serialize_lan_beacon({"m17", "Samsung M17", "192.168.1.50", 27185, fp});
    const auto parsed = parse_lan_beacon(wire, false);
    LIGHTCAM_CHECK(parsed.has_value() && parsed->lan_ip == "192.168.1.50");

    // Public IP rejected by default
    const auto pub_wire = serialize_lan_beacon({"pub", "Public", "8.8.8.8", 27185, fp});
    LIGHTCAM_CHECK(!parse_lan_beacon(pub_wire, false).has_value());

    AudioVideoSyncController sync;
    sync.update_video_pts(100000);
    LIGHTCAM_CHECK(sync.compute_audio_offset_us(115000) == 15000);
    LIGHTCAM_CHECK(sync.is_within_tolerance(100000));
}

void test_03_desktop_app_controller_end_to_end() {
    auto runner = std::make_shared<MockRcAdb>();
    auto sock = std::make_shared<MockRcSocket>();
    auto tls = std::make_shared<UnlinkedTlsProvider>();
    LightCamAppController app(runner, sock, tls);

    const auto devs = app.refresh_usb_devices();
    LIGHTCAM_CHECK(devs.size() == 1 && devs[0].id == "M17_RC");
    LIGHTCAM_CHECK(app.connect_usb_device("M17_RC").ok);
    LIGHTCAM_CHECK(app.session_state() == SessionState::Streaming);

    app.set_audio_volume(0.75f);
    app.set_audio_muted(true);
    LIGHTCAM_CHECK(app.is_audio_muted());

    // Start real MKV recording via controller, push 2 frames, stop with barrier
    LIGHTCAM_CHECK(app.start_mkv_recording("rc_controller.mkv", 1920, 1080).ok);
    for (uint64_t s = 1; s <= 2; ++s) {
        MediaPacket p;
        p.header.type = PacketType::Video;
        p.header.stream_id = 1;
        p.header.sequence_number = s;
        p.header.monotonic_timestamp_us = s * 16667ULL;
        p.header.flags = (s == 1) ? FlagKeyframe : FlagNone;
        p.payload = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x65, 0x88});
        app.recording_queue().push(std::move(p));
    }
    const auto rep = app.stop_recording();
    LIGHTCAM_CHECK(rep.status == IntegrityStatus::CompleteVerified);
    LIGHTCAM_CHECK(rep.packets_processed == 2);

    const auto diag = app.export_redacted_diagnostics_summary();
    LIGHTCAM_CHECK(diag.find("CompleteVerified") != std::string::npos);

    app.disconnect_active_session();
    LIGHTCAM_CHECK(app.session_state() == SessionState::Idle);
    std::remove("rc_controller.mkv");
}

void test_04_receiver_ready_and_stream_config_ack_handshake() {
    // 1. Control protocol roundtrip for ReceiverReady & StreamConfigAck
    ControlMessage parsed;
    const auto ready_pkt = make_control_packet({ControlCommand::ReceiverReady}, 1, 1000);
    LIGHTCAM_CHECK(parse_control_packet(ready_pkt, parsed) && parsed.command == ControlCommand::ReceiverReady);
    const auto ack_pkt = make_control_packet({ControlCommand::StreamConfigAck}, 2, 2000);
    LIGHTCAM_CHECK(parse_control_packet(ack_pkt, parsed) && parsed.command == ControlCommand::StreamConfigAck);

    // 2. AndroidWindowsSession emits ReceiverReady and replies with StreamConfigAck
    LoopbackHandshakeTransport transport;
    PipelineTelemetry pipe_tel;
    PreviewFrameQueue preview_q({}, pipe_tel);
    RecordingPacketQueue rec_q({}, pipe_tel);
    MediaPipelineFanout fanout(preview_q, &rec_q);
    StubDecoder dec;
    StubRenderer ren;
    FrameTelemetryTracker tracker;
    RuntimePipelineBridge bridge(dec, ren, tracker);
    WindowsDecodeCapabilities caps;
    CodecCapability h264;
    h264.codec = VideoCodec::H264;
    h264.hardware_state = CapabilityState::Detected;
    h264.max_width = 3840;
    h264.max_height = 2160;
    h264.max_fps = 60;
    caps.decoders.push_back(h264);

    AndroidWindowsSession session(transport, fanout, preview_q, dec, ren, tracker, bridge, caps);
    LIGHTCAM_CHECK(session.send_receiver_ready(1000));
    LIGHTCAM_CHECK(transport.outbound.size() == 1);
    LIGHTCAM_CHECK(parse_control_packet(transport.outbound[0], parsed) && parsed.command == ControlCommand::ReceiverReady);

    StreamConfigV11 cfg;
    cfg.device_id = "Samsung-M17";
    cfg.video_codec = PacketCodecId::H264;
    cfg.physical_width = 1080;
    cfg.physical_height = 2340;
    cfg.encoded_width = 1920;
    cfg.encoded_height = 1080;
    cfg.fps = 60;
    cfg.bitrate_bps = 16000000;
    cfg.codec_init_data = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E});

    std::vector<uint8_t> sc_bytes;
    LIGHTCAM_CHECK(serialize_stream_config_v11(cfg, sc_bytes));
    MediaPacket sc_pkt;
    sc_pkt.header.type = PacketType::StreamConfig;
    sc_pkt.header.stream_id = 0;
    sc_pkt.header.sequence_number = 1;
    sc_pkt.header.monotonic_timestamp_us = 2000;
    sc_pkt.payload = make_immutable_buffer(std::move(sc_bytes));
    transport.inbound.push_back(sc_pkt);

    const auto stats = session.poll_and_process_once(3000);
    LIGHTCAM_CHECK(stats.stream_config_applied);
    LIGHTCAM_CHECK(stats.stream_config_ack_sent);
    LIGHTCAM_CHECK(transport.outbound.size() == 2);
    LIGHTCAM_CHECK(parse_control_packet(transport.outbound[1], parsed) && parsed.command == ControlCommand::StreamConfigAck);
}

} // namespace

int main() {
    test_01_real_mkv_muxer_and_bmp_screenshot();
    test_02_lan_discovery_and_audio_sync();
    test_03_desktop_app_controller_end_to_end();
    test_04_receiver_ready_and_stream_config_ack_handshake();
    std::cout << "[PASS] All Release Candidate MKV muxer, BMP screenshot, LAN discovery, A/V sync, Desktop AppController, and ReceiverReady/StreamConfigAck handshake tests passed.\n";
    return 0;
}
