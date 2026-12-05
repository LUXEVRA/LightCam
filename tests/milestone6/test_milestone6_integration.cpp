#include "test_check.hpp"

#include "core/hardware_capabilities.hpp"
#include "core/telemetry.hpp"
#include "integration/android_windows_session.hpp"
#include "media/decoder/video_decoder_interface.hpp"
#include "media/framing/packet_protocol.hpp"
#include "media/framing/stream_config.hpp"
#include "media/queues/media_branch_queues.hpp"
#include "media/renderer/video_renderer_interface.hpp"
#include "quality_engine/runtime_pipeline_bridge.hpp"
#include "transport/adb_transport.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <iostream>
#include <memory>
#include <vector>

using namespace lightcam::core;
using namespace lightcam::media;
using namespace lightcam::quality;
using namespace lightcam::transport;
using namespace lightcam::integration;

namespace {

class MockLoopbackSocket final : public IStreamSocket {
public:
    bool open_ = false;
    std::vector<uint8_t> buf;
    bool connect_loopback(uint16_t) override { open_ = true; return true; }
    void close() override { open_ = false; }
    bool is_open() const override { return open_; }
    int64_t send_bytes(const uint8_t* d, size_t l) override {
        buf.insert(buf.end(), d, d + l);
        return static_cast<int64_t>(l);
    }
    int64_t recv_bytes(uint8_t* dst, size_t max_l) override {
        if (buf.empty()) return 0;
        const size_t n = std::min(max_l, buf.size());
        std::copy_n(buf.begin(), n, dst);
        buf.erase(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n));
        return static_cast<int64_t>(n);
    }
};

class MockAdb final : public IAdbProcessRunner {
public:
    ProcessResult run(const std::string&, const std::vector<std::string>& args) override {
        if (args.size() >= 2 && args[0] == "devices") return {true, 0, "List of devices attached\nM17_SIM device\n"};
        return {true, 0, ""};
    }
};

class MockDecoder final : public IVideoDecoder {
public:
    bool init_ = false;
    DecoderInitConfig cfg_;
    DecoderTelemetry stats_;
    std::deque<DecodedVideoFrame> q_;
    DecoderBackendType backend_type() const override { return DecoderBackendType::SoftwareFallback; }
    CapabilityState capability_state() const override { return CapabilityState::Detected; }
    std::vector<VideoCodec> supported_codecs() const override { return {VideoCodec::H264}; }
    MediaStatus initialize(const DecoderInitConfig& c) override { cfg_ = c; init_ = true; return {true, {}}; }
    bool negotiate_codec(VideoCodec c, uint32_t, uint32_t) const override { return c == VideoCodec::H264; }
    MediaStatus submit_packet(const MediaPacket& p) override {
        if (!init_) return {false, "uninit"};
        ++stats_.packets_submitted;
        DecodedVideoFrame f;
        f.sequence_number = p.header.sequence_number;
        f.monotonic_timestamp_us = p.header.monotonic_timestamp_us;
        f.width = cfg_.width;
        f.height = cfg_.height;
        f.pixel_format = PixelFormat::NV12;
        f.color_space = ((p.header.flags & FlagColorBT709) != 0) ? ColorSpace::BT709 : ColorSpace::BT601;
        f.color_range = ((p.header.flags & FlagColorFullRange) != 0) ? ColorRange::Full : ColorRange::Limited;
        q_.push_back(std::move(f));
        ++stats_.frames_decoded;
        return {true, {}};
    }
    std::optional<DecodedVideoFrame> retrieve_frame() override {
        if (q_.empty()) return std::nullopt;
        auto f = std::move(q_.front());
        q_.pop_front();
        return f;
    }
    void flush() override { q_.clear(); }
    void shutdown() override { init_ = false; }
    DecoderTelemetry telemetry() const override { return stats_; }
};

class MockRenderer final : public IVideoRenderer {
public:
    ColorRange last_range = ColorRange::Limited;
    RendererTelemetry stats_;
    RendererBackendType backend_type() const override { return RendererBackendType::D3D11Renderer; }
    CapabilityState capability_state() const override { return CapabilityState::Detected; }
    bool supports_zero_copy_gpu_surfaces() const override { return false; }
    MediaStatus initialize(const RendererInitConfig&) override { return {true, {}}; }
    MediaStatus resize_surface(uint32_t, uint32_t) override { return {true, {}}; }
    MediaStatus render_frame(const DecodedVideoFrame& f) override {
        last_range = f.color_range;
        ++stats_.frames_presented;
        return {true, {}};
    }
    void shutdown() override {}
    RendererTelemetry telemetry() const override { return stats_; }
};

void test_01_lcmp_v11_stream_config_and_negotiation() {
    StreamConfigV11 cfg;
    cfg.device_id = "Samsung-M17-5G";
    cfg.video_codec = PacketCodecId::HEVC;
    cfg.codec_profile = 1;
    cfg.codec_level = 150;
    cfg.physical_width = 1080;
    cfg.physical_height = 2340;
    cfg.encoded_width = 3840;
    cfg.encoded_height = 2160;
    cfg.fps = 60;
    cfg.bitrate_bps = 35000000;
    cfg.pixel_format = PixelFormat::NV12;
    cfg.color_space = ColorSpace::BT709;
    cfg.color_range = ColorRange::Full;
    cfg.orientation = Orientation::Landscape;
    cfg.frame_duration_us = 16667;
    cfg.codec_init_data = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x67, 0x42});
    cfg.audio_codec = PacketCodecId::Opus;
    cfg.audio_sample_rate_hz = 48000;
    cfg.audio_channels = 2;
    cfg.audio_frame_duration_us = 20000;
    cfg.supported_capabilities = CapHwH264Encode | CapHwHevcEncode | CapLowLatency;

    std::vector<uint8_t> bytes;
    LIGHTCAM_CHECK(serialize_stream_config_v11(cfg, bytes));

    StreamConfigV11 decoded;
    LIGHTCAM_CHECK(deserialize_stream_config_v11(bytes.data(), bytes.size(), decoded).valid);
    LIGHTCAM_CHECK(decoded.device_id == "Samsung-M17-5G");
    LIGHTCAM_CHECK(decoded.color_range == ColorRange::Full);
    LIGHTCAM_CHECK(decoded.audio_sample_rate_hz == 48000 && decoded.audio_channels == 2);

    // Oversized codec_init_data (>64 KiB) MUST be rejected cleanly
    StreamConfigV11 huge = cfg;
    huge.codec_init_data = make_immutable_buffer(std::vector<uint8_t>(kMaxCodecInitDataBytes + 1, 0xAA));
    LIGHTCAM_CHECK(!validate_stream_config(huge).valid);

    // Negotiation against legacy GT 710-like Windows PC (H.264 HW only up to 1920x1080)
    WindowsDecodeCapabilities legacy_win;
    legacy_win.decoders = {
        CodecCapability{VideoCodec::H264, CapabilityState::Verified, CapabilityState::Detected, 1920, 1080, 60, 0, true, false, "d3d11.h264"},
        CodecCapability{VideoCodec::HEVC, CapabilityState::Unavailable, CapabilityState::Unavailable, 0, 0, 0, 0, false, false, "none"}
    };
    const auto neg = negotiate_stream_config(decoded, legacy_win);
    LIGHTCAM_CHECK(neg.accepted && neg.renegotiation_required);
    LIGHTCAM_CHECK(neg.negotiated_config.video_codec == PacketCodecId::H264);
    LIGHTCAM_CHECK(neg.negotiated_config.encoded_width == 1920 && neg.negotiated_config.encoded_height == 1080);
    LIGHTCAM_CHECK(neg.resolution_classification == ResolutionClassification::Downscaled);
}

void test_02_android_to_windows_session_integration() {
    auto runner = std::make_shared<MockAdb>();
    auto sock = std::make_shared<MockLoopbackSocket>();
    AdbTransportBridge adb(AdbTransportConfig{}, runner, sock);
    LIGHTCAM_CHECK(adb.connect("M17_SIM").ok);

    // Android sends LCMP v1.1 StreamConfig packet + Video packet over ADB transport
    StreamConfigV11 cfg;
    cfg.device_id = "M17_SIM";
    cfg.video_codec = PacketCodecId::H264;
    cfg.physical_width = 1080;
    cfg.physical_height = 2340;
    cfg.encoded_width = 1920;
    cfg.encoded_height = 1080;
    cfg.fps = 60;
    cfg.color_space = ColorSpace::BT709;
    cfg.color_range = ColorRange::Full;
    cfg.codec_init_data = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x67, 0x42});

    std::vector<uint8_t> sc_payload;
    LIGHTCAM_CHECK(serialize_stream_config_v11(cfg, sc_payload));

    MediaPacket sc_pkt;
    sc_pkt.header.type = PacketType::StreamConfig;
    sc_pkt.header.stream_id = 0;
    sc_pkt.header.sequence_number = 1;
    sc_pkt.header.flags = FlagHasChecksum;
    sc_pkt.payload = make_immutable_buffer(std::move(sc_payload));
    LIGHTCAM_CHECK(adb.send_packet(sc_pkt).ok);

    MediaPacket v_pkt;
    v_pkt.header.type = PacketType::Video;
    v_pkt.header.stream_id = 1;
    v_pkt.header.sequence_number = 1;
    v_pkt.header.monotonic_timestamp_us = 10000;
    v_pkt.header.codec = PacketCodecId::H264;
    v_pkt.header.frame_width = 1920;
    v_pkt.header.frame_height = 1080;
    v_pkt.header.flags = FlagKeyframe | FlagColorBT709 | FlagColorFullRange | FlagHasChecksum;
    v_pkt.payload = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x65, 0x88});
    LIGHTCAM_CHECK(adb.send_packet(v_pkt).ok);

    PipelineTelemetry ptel;
    PreviewFrameQueue pv({8, PreviewDeliveryPolicy::LowLatency, 50000}, ptel);
    MediaPipelineFanout fanout(pv, nullptr);
    MockDecoder dec;
    MockRenderer ren;
    FrameTelemetryTracker perf;
    RuntimePipelineBridge bridge(dec, ren, perf);

    WindowsDecodeCapabilities win_caps;
    win_caps.decoders = {
        CodecCapability{VideoCodec::H264, CapabilityState::Verified, CapabilityState::Detected, 3840, 2160, 60, 0, true, false, "d3d11.h264"}
    };

    AndroidWindowsSession session(adb, fanout, pv, dec, ren, perf, bridge, win_caps);
    const auto st = session.poll_and_process_once(20000);
    LIGHTCAM_CHECK(st.packets_received == 2);
    LIGHTCAM_CHECK(st.stream_config_applied);
    LIGHTCAM_CHECK(st.frames_decoded == 1 && st.frames_rendered == 1);
    LIGHTCAM_CHECK(ren.last_range == ColorRange::Full);
    LIGHTCAM_CHECK(bridge.snapshot().delivered_fps > 0.0);
}

} // namespace

int main() {
    test_01_lcmp_v11_stream_config_and_negotiation();
    test_02_android_to_windows_session_integration();
    std::cout << "[PASS] All Milestone 6 LCMP v1.1 StreamConfig & Android-Windows integration tests passed.\n";
    return 0;
}
