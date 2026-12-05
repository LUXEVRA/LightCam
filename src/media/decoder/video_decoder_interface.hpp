#pragma once

#include "core/capability_state.hpp"
#include "core/hardware_capabilities.hpp"
#include "media/framing/packet_protocol.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lightcam::media {

enum class DecoderBackendType {
    D3D11Hardware,
    FFmpeg,
    MediaFoundation,
    SoftwareFallback
};

inline std::string to_string(DecoderBackendType b) {
    switch (b) {
        case DecoderBackendType::D3D11Hardware:    return "D3D11 Hardware";
        case DecoderBackendType::FFmpeg:           return "FFmpeg";
        case DecoderBackendType::MediaFoundation:  return "Media Foundation";
        case DecoderBackendType::SoftwareFallback: return "Software Fallback";
    }
    return "Software Fallback";
}

enum class PixelFormat {
    Unknown,
    NV12,
    P010,
    YUV420P,
    BGRA8
};

struct DecoderInitConfig {
    core::VideoCodec codec = core::VideoCodec::H264;
    uint32_t width = 1920;
    uint32_t height = 1080;
    bool prefer_hardware = true;
    bool low_latency = true;
    SharedImmutableBuffer codec_extradata; // SPS/PPS/VPS if available
};

struct DecodedVideoFrame {
    uint64_t sequence_number = 0;
    uint64_t monotonic_timestamp_us = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    PixelFormat pixel_format = PixelFormat::Unknown;
    core::ColorSpace color_space = core::ColorSpace::BT709;
    core::ColorRange color_range = core::ColorRange::Limited;
    core::Orientation orientation = core::Orientation::Landscape;

    bool is_gpu_surface = false;
    // Reference-counted GPU surface owner (e.g., std::shared_ptr<void> wrapping AddRef'd
    // ID3D11Texture2D* with Release() deleter). Guarantees texture survives until renderer finishes.
    std::shared_ptr<void> gpu_surface_ref;

    // CPU-decoded plane buffer (used on software fallback path; uploaded to reusable GPU texture).
    SharedImmutableBuffer cpu_plane_buffer;

    void* native_surface_handle() const noexcept { return gpu_surface_ref.get(); }
};

struct DecoderTelemetry {
    uint64_t packets_submitted = 0;
    uint64_t frames_decoded = 0;
    uint64_t decode_errors = 0;
    uint64_t backpressure_retries = 0;
    uint64_t last_decode_time_us = 0;
};

struct MediaStatus {
    bool ok = false;
    std::string message;
};

class IVideoDecoder {
public:
    virtual ~IVideoDecoder() = default;

    virtual DecoderBackendType backend_type() const = 0;
    virtual core::CapabilityState capability_state() const = 0;
    virtual std::vector<core::VideoCodec> supported_codecs() const = 0;

    virtual MediaStatus initialize(const DecoderInitConfig& config) = 0;
    virtual bool negotiate_codec(core::VideoCodec codec, uint32_t width, uint32_t height) const = 0;
    virtual MediaStatus submit_packet(const MediaPacket& packet) = 0;
    virtual std::optional<DecodedVideoFrame> retrieve_frame() = 0;
    virtual void flush() = 0;
    virtual void shutdown() = 0;
    virtual DecoderTelemetry telemetry() const = 0;
};

class PlaceholderDecoderBackend final : public IVideoDecoder {
public:
    explicit PlaceholderDecoderBackend(DecoderBackendType backend)
        : backend_(backend) {}

    DecoderBackendType backend_type() const override { return backend_; }
    core::CapabilityState capability_state() const override { return core::CapabilityState::NotTested; }
    std::vector<core::VideoCodec> supported_codecs() const override { return {}; }

    MediaStatus initialize(const DecoderInitConfig&) override {
        return {false, to_string(backend_) + " decoder backend is a placeholder (NOT TESTED on this host)."};
    }
    bool negotiate_codec(core::VideoCodec, uint32_t, uint32_t) const override { return false; }
    MediaStatus submit_packet(const MediaPacket&) override {
        return {false, to_string(backend_) + " decoder backend not implemented on this host."};
    }
    std::optional<DecodedVideoFrame> retrieve_frame() override { return std::nullopt; }
    void flush() override {}
    void shutdown() override {}
    DecoderTelemetry telemetry() const override { return {}; }

private:
    DecoderBackendType backend_;
};

} // namespace lightcam::media
