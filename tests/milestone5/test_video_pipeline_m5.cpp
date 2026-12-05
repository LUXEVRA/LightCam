// ============================================================================
// LightCam Milestone 5 — Portable Video Pipeline & M4.1 Fix Automated Tests
// Runs on Linux & Windows in Debug, Release (-DNDEBUG), and ASan/UBSan.
// Uses clearly labelled mock decoder/renderer for portable logic verification;
// never claims real GPU decoding or Windows D3D11 rendering from mocks.
// ============================================================================

#include "test_check.hpp"

#include "core/quality_profile.hpp"
#include "core/telemetry.hpp"
#include "media/decoder/video_decoder_interface.hpp"
#include "media/decoder/win_mf_d3d11_decoder.hpp"
#include "media/framing/packet_protocol.hpp"
#include "media/queues/media_branch_queues.hpp"
#include "media/renderer/video_renderer_interface.hpp"
#include "media/renderer/win_d3d11_renderer.hpp"
#include "quality_engine/runtime_pipeline_bridge.hpp"
#include "recording/recording_coordinator.hpp"
#include "transport/wireless_transport.hpp"

#include <cmath>
#include <cstdint>
#include <deque>
#include <iostream>
#include <vector>

using namespace lightcam::core;
using namespace lightcam::media;
using namespace lightcam::quality;
using namespace lightcam::recording;
using namespace lightcam::transport;

namespace {

// Clearly labelled unit-test mock decoder (NOT a real GPU hardware decoder)
class MockVideoDecoder final : public IVideoDecoder {
public:
    bool simulate_device_loss = false;
    bool initialized_ = false;
    DecoderInitConfig cfg_;
    DecoderTelemetry stats_;
    std::deque<DecodedVideoFrame> out_frames_;

    DecoderBackendType backend_type() const override { return DecoderBackendType::SoftwareFallback; }
    CapabilityState capability_state() const override { return CapabilityState::Detected; }
    std::vector<VideoCodec> supported_codecs() const override { return {VideoCodec::H264, VideoCodec::HEVC}; }

    MediaStatus initialize(const DecoderInitConfig& config) override {
        if (config.width == 0 || config.height == 0) return {false, "Invalid dimensions"};
        cfg_ = config;
        initialized_ = true;
        simulate_device_loss = false;
        out_frames_.clear();
        return {true, "MockVideoDecoder initialized (unit test only)"};
    }

    bool negotiate_codec(VideoCodec codec, uint32_t w, uint32_t h) const override {
        return (codec == VideoCodec::H264 || codec == VideoCodec::HEVC) && w <= 3840 && h <= 2160;
    }

    MediaStatus submit_packet(const MediaPacket& packet) override {
        if (!initialized_) return {false, "Not initialized"};
        if (simulate_device_loss) {
            ++stats_.decode_errors;
            return {false, "Simulated device loss"};
        }
        if (!packet.payload || packet.payload->empty()) {
            ++stats_.decode_errors;
            return {false, "Empty packet rejected"};
        }
        ++stats_.packets_submitted;
        DecodedVideoFrame f;
        f.sequence_number = packet.header.sequence_number;
        f.monotonic_timestamp_us = packet.header.monotonic_timestamp_us;
        f.width = packet.header.frame_width > 0 ? packet.header.frame_width : cfg_.width;
        f.height = packet.header.frame_height > 0 ? packet.header.frame_height : cfg_.height;
        f.pixel_format = PixelFormat::NV12;
        f.color_space = ((packet.header.flags & FlagColorBT709) != 0) ? ColorSpace::BT709 : ColorSpace::BT601;
        f.orientation = (packet.header.orientation == 1) ? Orientation::Portrait : Orientation::Landscape;
        out_frames_.push_back(std::move(f));
        ++stats_.frames_decoded;
        stats_.last_decode_time_us = 1200;
        return {true, {}};
    }

    std::optional<DecodedVideoFrame> retrieve_frame() override {
        if (out_frames_.empty()) return std::nullopt;
        auto f = std::move(out_frames_.front());
        out_frames_.pop_front();
        return f;
    }

    void flush() override { out_frames_.clear(); }
    void shutdown() override { initialized_ = false; out_frames_.clear(); }
    DecoderTelemetry telemetry() const override { return stats_; }
};

class MockVideoRenderer final : public IVideoRenderer {
public:
    bool initialized_ = false;
    uint32_t vp_w_ = 0, vp_h_ = 0;
    ColorSpace last_cs_ = ColorSpace::BT601;
    RendererTelemetry stats_;

    RendererBackendType backend_type() const override { return RendererBackendType::D3D11Renderer; }
    CapabilityState capability_state() const override { return CapabilityState::Detected; }
    bool supports_zero_copy_gpu_surfaces() const override { return false; }

    MediaStatus initialize(const RendererInitConfig& config) override {
        vp_w_ = config.viewport_width;
        vp_h_ = config.viewport_height;
        initialized_ = true;
        return {true, "MockVideoRenderer initialized (unit test only)"};
    }
    MediaStatus resize_surface(uint32_t w, uint32_t h) override {
        if (!initialized_ || w == 0 || h == 0) return {false, "Invalid resize"};
        vp_w_ = w;
        vp_h_ = h;
        return {true, {}};
    }
    MediaStatus render_frame(const DecodedVideoFrame& frame) override {
        if (!initialized_ || frame.width == 0 || frame.height == 0) {
            ++stats_.present_errors;
            return {false, "Invalid frame"};
        }
        last_cs_ = frame.color_space;
        ++stats_.frames_presented;
        stats_.last_render_time_us = 500;
        return {true, {}};
    }
    void shutdown() override { initialized_ = false; }
    RendererTelemetry telemetry() const override { return stats_; }
};

MediaPacket make_v_pkt(uint64_t seq, uint64_t ts_us, uint16_t w, uint16_t h, uint8_t orient, uint16_t flags) {
    MediaPacket p;
    p.header.type = PacketType::Video;
    p.header.stream_id = 1;
    p.header.sequence_number = seq;
    p.header.monotonic_timestamp_us = ts_us;
    p.header.codec = PacketCodecId::H264;
    p.header.frame_width = w;
    p.header.frame_height = h;
    p.header.orientation = orient;
    p.header.flags = flags;
    p.payload = make_immutable_buffer(std::vector<uint8_t>{0x00, 0x00, 0x00, 0x01, 0x65, 0x88});
    return p;
}

void test_01_m41_outstanding_review_fixes() {
    // 1. Strict SHA-256 fingerprint validation (must be 64 hex chars or 32 colon-separated byte pairs)
    LIGHTCAM_CHECK(!WirelessTransportManager::is_valid_sha256_fingerprint("SHA256:SHORT"));
    LIGHTCAM_CHECK(!WirelessTransportManager::is_valid_sha256_fingerprint("SHA256:0123456789ABCDEF0123456789ABCDEF")); // only 32 hex chars
    LIGHTCAM_CHECK(!WirelessTransportManager::is_valid_sha256_fingerprint("MD5:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"));
    LIGHTCAM_CHECK(WirelessTransportManager::is_valid_sha256_fingerprint(
        "SHA256:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"));
    LIGHTCAM_CHECK(WirelessTransportManager::is_valid_sha256_fingerprint(
        "SHA256:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:AB:CD:EF"));

    // 3. NotImplementedProductionMuxer MUST report is_production_backend() == false & is_implemented() == false
    NotImplementedProductionMuxer prod;
    LIGHTCAM_CHECK(!prod.is_production_backend());
    LIGHTCAM_CHECK(!prod.is_implemented());
    LIGHTCAM_CHECK(!prod.open({}).ok);
}

void test_02_aspect_ratio_viewport_math() {
    // 16:9 4K in 16:9 1080p viewport -> exact full fit
    const auto fit = compute_aspect_fitted_viewport(3840, 2160, 1920, 1080, true);
    LIGHTCAM_CHECK(std::abs(fit.x) < 0.01f && std::abs(fit.y) < 0.01f);
    LIGHTCAM_CHECK(std::abs(fit.width - 1920.0f) < 0.01f && std::abs(fit.height - 1080.0f) < 0.01f);

    // 9:16 portrait phone in 16:9 landscape monitor -> pillarboxed cleanly
    const auto portrait = compute_aspect_fitted_viewport(1080, 1920, 1920, 1080, true);
    LIGHTCAM_CHECK(portrait.x > 0.0f && std::abs(portrait.y) < 0.01f);
    LIGHTCAM_CHECK(std::abs(portrait.height - 1080.0f) < 0.01f);
    LIGHTCAM_CHECK(std::abs(portrait.width - 607.5f) < 0.1f);
}

void test_03_decoder_renderer_queue_and_resolution_switching() {
    PipelineTelemetry pipe_tel;
    PreviewFrameQueue preview({8, PreviewDeliveryPolicy::Normal, 0}, pipe_tel);
    MockVideoDecoder decoder;
    MockVideoRenderer renderer;
    FrameTelemetryTracker perf_tracker;

    LIGHTCAM_CHECK(decoder.negotiate_codec(VideoCodec::H264, 3840, 2160));
    LIGHTCAM_CHECK(!decoder.negotiate_codec(VideoCodec::AV1, 3840, 2160));
    LIGHTCAM_CHECK(decoder.initialize({VideoCodec::H264, 1920, 1080, true, true, nullptr}).ok);
    LIGHTCAM_CHECK(renderer.initialize({nullptr, 1920, 1080, false, true}).ok);

    // Invalid empty packet rejected
    MediaPacket empty_pkt;
    LIGHTCAM_CHECK(!decoder.submit_packet(empty_pkt).ok);
    LIGHTCAM_CHECK(decoder.telemetry().decode_errors == 1);

    // Push 1080p landscape (BT.709), then switch to 1440p landscape, then 4K portrait (BT.601)
    preview.push(make_v_pkt(1, 10000, 1920, 1080, 0, FlagKeyframe | FlagColorBT709));
    preview.push(make_v_pkt(2, 26667, 2560, 1440, 0, FlagKeyframe | FlagColorBT709));
    preview.push(make_v_pkt(3, 43333, 2160, 3840, 1, FlagKeyframe));

    uint64_t expected_ts[3] = {10000, 26667, 43333};
    uint32_t expected_w[3] = {1920, 2560, 2160};
    for (int i = 0; i < 3; ++i) {
        auto pkt = preview.pop_for_presentation(expected_ts[i] + 5000);
        LIGHTCAM_CHECK(pkt.has_value());
        LIGHTCAM_CHECK(decoder.submit_packet(*pkt).ok);
        auto frame = decoder.retrieve_frame();
        LIGHTCAM_CHECK(frame.has_value());
        LIGHTCAM_CHECK(frame->monotonic_timestamp_us == expected_ts[i]);
        LIGHTCAM_CHECK(frame->width == expected_w[i]);
        LIGHTCAM_CHECK(renderer.render_frame(*frame).ok);
        perf_tracker.record_rendered(16.667, {4.0, 2.0, 1.2, 0.5});
    }
    LIGHTCAM_CHECK(renderer.last_cs_ == ColorSpace::BT601);
    LIGHTCAM_CHECK(renderer.resize_surface(2560, 1440).ok);

    // Device loss error & recovery
    decoder.simulate_device_loss = true;
    LIGHTCAM_CHECK(!decoder.submit_packet(make_v_pkt(4, 60000, 1920, 1080, 0, FlagKeyframe)).ok);
    LIGHTCAM_CHECK(decoder.initialize({VideoCodec::H264, 1920, 1080, true, true, nullptr}).ok);
    LIGHTCAM_CHECK(decoder.submit_packet(make_v_pkt(5, 76667, 1920, 1080, 0, FlagKeyframe)).ok);

    // Part 3: RuntimePipelineBridge strictly separates Requested FPS vs. Delivered FPS
    RuntimePipelineBridge bridge(decoder, renderer, perf_tracker);
    bridge.set_requested_profile(standard_quality_profiles()[5]); // 4K60 requested
    bridge.update_active_decode_path(false, true, {2160, 3840});
    const auto status = bridge.snapshot();
    LIGHTCAM_CHECK(status.requested_fps == 60);
    LIGHTCAM_CHECK(status.delivered_fps > 58.0 && status.delivered_fps < 62.0);
    LIGHTCAM_CHECK(!status.hardware_decode_active && status.software_fallback_active);
    LIGHTCAM_CHECK(status.requested_resolution == (Resolution{3840, 2160}));
    LIGHTCAM_CHECK(status.actual_output_resolution == (Resolution{2160, 3840}));

#ifndef _WIN32
    // On Linux, actual Windows classes MUST honestly report NOT TESTED (never pretend HW works!)
    WindowsMfD3D11Decoder win_dec;
    WindowsD3D11Renderer win_ren;
    LIGHTCAM_CHECK(win_dec.capability_state() == CapabilityState::NotTested);
    LIGHTCAM_CHECK(win_ren.capability_state() == CapabilityState::NotTested);
    LIGHTCAM_CHECK(!win_dec.initialize({}).ok);
    LIGHTCAM_CHECK(!win_ren.initialize({}).ok);
#endif
}


void test_04_m5_hardening_surface_lifetime_and_color_range() {
    // 1. Reference-counted GPU surface lifetime: custom COM-style deleter fires ONLY after renderer releases frame
    bool released = false;
    int fake_com_tex = 42;
    DecodedVideoFrame frame;
    frame.width = 1920;
    frame.height = 1080;
    frame.pixel_format = PixelFormat::NV12;
    frame.color_space = ColorSpace::BT709;
    frame.color_range = ColorRange::Full;
    frame.is_gpu_surface = true;
    frame.gpu_surface_ref = std::shared_ptr<void>(&fake_com_tex, [&](void*) { released = true; });
    LIGHTCAM_CHECK(frame.native_surface_handle() == &fake_com_tex);
    LIGHTCAM_CHECK(!released);

    {
        std::shared_ptr<void> renderer_hold = frame.gpu_surface_ref;
        frame.gpu_surface_ref.reset(); // Decoder/queue releases its reference
        LIGHTCAM_CHECK(!released);     // Texture MUST stay alive while renderer holds it!
    }
    LIGHTCAM_CHECK(released);          // Now released cleanly!

    // 2. Verify FlagColorFullRange survives LCMP v1 serialization
    MediaPacket full_pkt = make_v_pkt(10, 50000, 2560, 1440, 0, FlagKeyframe | FlagColorBT709 | FlagColorFullRange | FlagHasChecksum);
    std::vector<uint8_t> wire;
    LIGHTCAM_CHECK(serialize_packet(full_pkt, wire));
    MediaPacket dec;
    LIGHTCAM_CHECK(deserialize_single_packet(wire.data(), wire.size(), dec) == ParseError::None);
    LIGHTCAM_CHECK((dec.header.flags & FlagColorFullRange) != 0);

    // 3. Verify P010 pixel format is preserved distinctly from NV12
    DecodedVideoFrame p010_frame;
    p010_frame.pixel_format = PixelFormat::P010;
    LIGHTCAM_CHECK(p010_frame.pixel_format != PixelFormat::NV12);
}

} // namespace

int main() {
    test_01_m41_outstanding_review_fixes();
    test_02_aspect_ratio_viewport_math();
    test_03_decoder_renderer_queue_and_resolution_switching();
    test_04_m5_hardening_surface_lifetime_and_color_range();
    std::cout << "[PASS] All Milestone 5 portable video pipeline, aspect-ratio, bridge, and M4.1 regression tests passed.\n";
    return 0;
}
