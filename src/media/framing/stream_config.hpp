#pragma once

#include "core/hardware_capabilities.hpp"
#include "core/quality_profile.hpp"
#include "media/decoder/video_decoder_interface.hpp"
#include "media/framing/packet_protocol.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lightcam::media {

constexpr uint32_t kStreamConfigMagic = 0x4C435343U; // "LCSC"
constexpr uint16_t kStreamConfigVersionV11 = 0x0101U; // LCMP v1.1
constexpr size_t kMaxDeviceIdBytes = 128U;
constexpr size_t kMaxCodecInitDataBytes = 64U * 1024U; // 64 KiB cap (never unbounded)

enum StreamCapabilityBits : uint32_t {
    CapNone          = 0x0000,
    CapHwH264Encode  = 0x0001,
    CapHwHevcEncode  = 0x0002,
    CapHwAv1Encode   = 0x0004,
    CapLowLatency    = 0x0008,
    Cap1440pSupported = 0x0010,
    Cap4kSupported   = 0x0020,
    CapPlaybackAudio = 0x0040
};

// Backward-compatible LCMP v1.1 StreamConfig payload carried inside PacketType::StreamConfig.
struct StreamConfigV11 {
    uint16_t config_version = kStreamConfigVersionV11;
    std::string device_id;

    // Video configuration
    PacketCodecId video_codec = PacketCodecId::H264;
    uint32_t codec_profile = 0;
    uint32_t codec_level = 0;
    uint32_t physical_width = 0;
    uint32_t physical_height = 0;
    uint32_t encoded_width = 0;
    uint32_t encoded_height = 0;
    uint32_t fps = 0;
    uint64_t bitrate_bps = 0;
    PixelFormat pixel_format = PixelFormat::NV12;
    core::ColorSpace color_space = core::ColorSpace::BT709;
    core::ColorRange color_range = core::ColorRange::Limited;
    core::Orientation orientation = core::Orientation::Landscape;
    uint32_t timebase_num = 1;
    uint32_t timebase_den = 1000000;
    uint64_t frame_duration_us = 0;
    SharedImmutableBuffer codec_init_data; // SPS/PPS/VPS extradata (<= 64 KiB)

    // Audio configuration
    PacketCodecId audio_codec = PacketCodecId::Unknown;
    uint32_t audio_sample_rate_hz = 0;
    uint16_t audio_channels = 0;
    uint32_t audio_frame_duration_us = 0;

    // Advertised device capabilities bitmask
    uint32_t supported_capabilities = CapNone;
};

struct StreamConfigValidation {
    bool valid = false;
    std::string error;
};

struct StreamNegotiationResult {
    bool accepted = false;
    bool renegotiation_required = false;
    StreamConfigV11 negotiated_config;
    core::ResolutionClassification resolution_classification = core::ResolutionClassification::Unsupported;
    std::string explanation;
};

StreamConfigValidation validate_stream_config(const StreamConfigV11& cfg);

bool serialize_stream_config_v11(const StreamConfigV11& cfg, std::vector<uint8_t>& out_payload);
StreamConfigValidation deserialize_stream_config_v11(const uint8_t* data, size_t size, StreamConfigV11& out_cfg);

// Deterministic negotiation when Android StreamConfig and Windows decode capabilities differ.
StreamNegotiationResult negotiate_stream_config(
    const StreamConfigV11& android_offer,
    const core::WindowsDecodeCapabilities& windows_caps);

} // namespace lightcam::media
