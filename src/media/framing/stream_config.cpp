#include "stream_config.hpp"


#include <algorithm>
#include <cstring>

namespace lightcam::media {
namespace {

void push_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFU));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFU));
}

void push_u32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFU));
}

void push_u64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFU));
}

bool read_u16(const uint8_t* d, size_t sz, size_t& off, uint16_t& v) {
    if (off + 2 > sz) return false;
    v = static_cast<uint16_t>(d[off]) | (static_cast<uint16_t>(d[off + 1]) << 8);
    off += 2;
    return true;
}

bool read_u32(const uint8_t* d, size_t sz, size_t& off, uint32_t& v) {
    if (off + 4 > sz) return false;
    v = static_cast<uint32_t>(d[off]) |
        (static_cast<uint32_t>(d[off + 1]) << 8) |
        (static_cast<uint32_t>(d[off + 2]) << 16) |
        (static_cast<uint32_t>(d[off + 3]) << 24);
    off += 4;
    return true;
}

bool read_u64(const uint8_t* d, size_t sz, size_t& off, uint64_t& v) {
    if (off + 8 > sz) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) v |= (static_cast<uint64_t>(d[off + i]) << (i * 8));
    off += 8;
    return true;
}

core::VideoCodec to_core_codec(PacketCodecId c) {
    if (c == PacketCodecId::HEVC) return core::VideoCodec::HEVC;
    if (c == PacketCodecId::AV1) return core::VideoCodec::AV1;
    return core::VideoCodec::H264;
}

} // namespace

StreamConfigValidation validate_stream_config(const StreamConfigV11& cfg) {
    if (cfg.config_version != kStreamConfigVersionV11) {
        return {false, "Unsupported StreamConfig version (expected LCMP v1.1 / 0x0101)."};
    }
    if (cfg.device_id.empty() || cfg.device_id.size() > kMaxDeviceIdBytes) {
        return {false, "Invalid device_id length (must be 1..128 bytes)."};
    }
    if (cfg.video_codec != PacketCodecId::H264 &&
        cfg.video_codec != PacketCodecId::HEVC &&
        cfg.video_codec != PacketCodecId::AV1) {
        return {false, "Unsupported video codec in StreamConfig."};
    }
    if (cfg.encoded_width < 160 || cfg.encoded_height < 160 ||
        cfg.encoded_width > 7680 || cfg.encoded_height > 7680 ||
        (cfg.encoded_width % 2) != 0 || (cfg.encoded_height % 2) != 0) {
        return {false, "Invalid encoded video dimensions."};
    }
    if (cfg.fps < 1 || cfg.fps > 240) {
        return {false, "Invalid FPS (must be 1..240)."};
    }
    if (cfg.timebase_num == 0 || cfg.timebase_den == 0) {
        return {false, "Invalid zero timebase."};
    }
    if (cfg.codec_init_data && cfg.codec_init_data->size() > kMaxCodecInitDataBytes) {
        return {false, "codec_init_data exceeds 64 KiB safety limit."};
    }
    if (cfg.audio_codec != PacketCodecId::Unknown) {
        if (cfg.audio_sample_rate_hz < 8000 || cfg.audio_sample_rate_hz > 192000 ||
            cfg.audio_channels == 0 || cfg.audio_channels > 8) {
            return {false, "Invalid audio sample rate or channel count."};
        }
    }
    return {true, {}};
}

bool serialize_stream_config_v11(const StreamConfigV11& cfg, std::vector<uint8_t>& out_payload) {
    if (!validate_stream_config(cfg).valid) return false;
    out_payload.clear();
    out_payload.reserve(128 + cfg.device_id.size() + (cfg.codec_init_data ? cfg.codec_init_data->size() : 0));

    push_u32(out_payload, kStreamConfigMagic);
    push_u16(out_payload, cfg.config_version);
    push_u16(out_payload, static_cast<uint16_t>(cfg.device_id.size()));
    out_payload.insert(out_payload.end(), cfg.device_id.begin(), cfg.device_id.end());

    out_payload.push_back(static_cast<uint8_t>(cfg.video_codec));
    out_payload.push_back(static_cast<uint8_t>(cfg.pixel_format));
    out_payload.push_back(static_cast<uint8_t>(cfg.color_space));
    out_payload.push_back(static_cast<uint8_t>(cfg.color_range));
    out_payload.push_back(static_cast<uint8_t>(cfg.orientation));
    out_payload.push_back(static_cast<uint8_t>(cfg.audio_codec));

    push_u32(out_payload, cfg.codec_profile);
    push_u32(out_payload, cfg.codec_level);
    push_u32(out_payload, cfg.physical_width);
    push_u32(out_payload, cfg.physical_height);
    push_u32(out_payload, cfg.encoded_width);
    push_u32(out_payload, cfg.encoded_height);
    push_u32(out_payload, cfg.fps);
    push_u64(out_payload, cfg.bitrate_bps);
    push_u32(out_payload, cfg.timebase_num);
    push_u32(out_payload, cfg.timebase_den);
    push_u64(out_payload, cfg.frame_duration_us);
    push_u32(out_payload, cfg.audio_sample_rate_hz);
    push_u16(out_payload, cfg.audio_channels);
    push_u32(out_payload, cfg.audio_frame_duration_us);
    push_u32(out_payload, cfg.supported_capabilities);

    const uint32_t init_sz = cfg.codec_init_data ? static_cast<uint32_t>(cfg.codec_init_data->size()) : 0U;
    push_u32(out_payload, init_sz);
    if (init_sz > 0) {
        out_payload.insert(out_payload.end(), cfg.codec_init_data->begin(), cfg.codec_init_data->end());
    }
    return true;
}

StreamConfigValidation deserialize_stream_config_v11(const uint8_t* data, size_t size, StreamConfigV11& out_cfg) {
    if (!data || size < 12) return {false, "Truncated StreamConfig payload."};
    size_t off = 0;
    uint32_t magic = 0;
    uint16_t ver = 0;
    uint16_t dev_len = 0;
    if (!read_u32(data, size, off, magic) || magic != kStreamConfigMagic) {
        return {false, "Invalid StreamConfig magic."};
    }
    if (!read_u16(data, size, off, ver) || ver != kStreamConfigVersionV11) {
        return {false, "Unsupported StreamConfig version."};
    }
    if (!read_u16(data, size, off, dev_len) || dev_len == 0 || dev_len > kMaxDeviceIdBytes || off + dev_len > size) {
        return {false, "Invalid or truncated device_id in StreamConfig."};
    }

    StreamConfigV11 cfg;
    cfg.config_version = ver;
    cfg.device_id.assign(reinterpret_cast<const char*>(data + off), dev_len);
    off += dev_len;

    if (off + 6 > size) return {false, "Truncated codec/color metadata in StreamConfig."};
    cfg.video_codec = static_cast<PacketCodecId>(data[off++]);
    cfg.pixel_format = static_cast<PixelFormat>(data[off++]);
    cfg.color_space = static_cast<core::ColorSpace>(data[off++]);
    cfg.color_range = static_cast<core::ColorRange>(data[off++]);
    cfg.orientation = static_cast<core::Orientation>(data[off++]);
    cfg.audio_codec = static_cast<PacketCodecId>(data[off++]);

    uint32_t init_sz = 0;
    if (!read_u32(data, size, off, cfg.codec_profile) ||
        !read_u32(data, size, off, cfg.codec_level) ||
        !read_u32(data, size, off, cfg.physical_width) ||
        !read_u32(data, size, off, cfg.physical_height) ||
        !read_u32(data, size, off, cfg.encoded_width) ||
        !read_u32(data, size, off, cfg.encoded_height) ||
        !read_u32(data, size, off, cfg.fps) ||
        !read_u64(data, size, off, cfg.bitrate_bps) ||
        !read_u32(data, size, off, cfg.timebase_num) ||
        !read_u32(data, size, off, cfg.timebase_den) ||
        !read_u64(data, size, off, cfg.frame_duration_us) ||
        !read_u32(data, size, off, cfg.audio_sample_rate_hz) ||
        !read_u16(data, size, off, cfg.audio_channels) ||
        !read_u32(data, size, off, cfg.audio_frame_duration_us) ||
        !read_u32(data, size, off, cfg.supported_capabilities) ||
        !read_u32(data, size, off, init_sz)) {
        return {false, "Truncated numeric fields in StreamConfig."};
    }

    if (init_sz > kMaxCodecInitDataBytes || off + init_sz > size) {
        return {false, "Invalid or oversized codec_init_data in StreamConfig."};
    }
    if (init_sz > 0) {
        std::vector<uint8_t> init_vec(data + off, data + off + init_sz);
        cfg.codec_init_data = make_immutable_buffer(std::move(init_vec));
    }

    const auto val = validate_stream_config(cfg);
    if (!val.valid) return val;
    out_cfg = std::move(cfg);
    return {true, {}};
}

StreamNegotiationResult negotiate_stream_config(
    const StreamConfigV11& android_offer,
    const core::WindowsDecodeCapabilities& windows_caps) {

    StreamNegotiationResult res;
    const auto val = validate_stream_config(android_offer);
    if (!val.valid) {
        res.accepted = false;
        res.explanation = "Rejected invalid Android StreamConfig: " + val.error;
        return res;
    }

    const core::Resolution offer_res{android_offer.encoded_width, android_offer.encoded_height};
    const core::Resolution phys_res{android_offer.physical_width, android_offer.physical_height};
    const core::VideoCodec req_codec = to_core_codec(android_offer.video_codec);

    auto supports = [&](core::VideoCodec c, uint32_t w, uint32_t h, uint32_t fps) -> bool {
        for (const auto& d : windows_caps.decoders) {
            if (d.codec != c) continue;
            if (!core::is_usable_capability(d.hardware_state) &&
                !core::is_usable_capability(d.software_fallback_state)) {
                continue;
            }
            const bool dim_ok = (std::max(d.max_width, d.max_height) >= std::max(w, h)) &&
                                (std::min(d.max_width, d.max_height) >= std::min(w, h));
            const bool fps_ok = (d.max_fps == 0 || d.max_fps >= fps);
            if (dim_ok && fps_ok) return true;
        }
        return false;
    };

    if (supports(req_codec, offer_res.width, offer_res.height, android_offer.fps)) {
        res.accepted = true;
        res.renegotiation_required = false;
        res.negotiated_config = android_offer;
        const auto cls = core::classify_resolution_core(offer_res, phys_res, true);
        res.resolution_classification = cls.classification;
        res.explanation = "Accepted Android StreamConfig (" + core::to_string(req_codec) + " " +
                          offer_res.to_string() + "@" + std::to_string(android_offer.fps) + " FPS, " +
                          core::to_string(cls.classification) + ").";
        return res;
    }

    // Negotiate fallback to mutually supported H.264 if Windows lacks HEVC/AV1 or offered resolution.
    for (const auto& d : windows_caps.decoders) {
        if (d.codec == core::VideoCodec::H264 &&
            (core::is_usable_capability(d.hardware_state) || core::is_usable_capability(d.software_fallback_state)) &&
            d.max_width >= 160 && d.max_height >= 160) {
            res.accepted = true;
            res.renegotiation_required = true;
            res.negotiated_config = android_offer;
            res.negotiated_config.video_codec = PacketCodecId::H264;
            res.negotiated_config.encoded_width = std::min(android_offer.encoded_width, d.max_width);
            res.negotiated_config.encoded_height = std::min(android_offer.encoded_height, d.max_height);
            if (d.max_fps > 0) {
                res.negotiated_config.fps = std::min(android_offer.fps, d.max_fps);
            }
            const core::Resolution neg_res{res.negotiated_config.encoded_width, res.negotiated_config.encoded_height};
            res.resolution_classification = core::classify_resolution_core(neg_res, phys_res, true).classification;
            res.explanation = "Renegotiated Android offer (" + core::to_string(req_codec) + " " +
                              offer_res.to_string() + ") to mutually supported H.264 " +
                              neg_res.to_string() + "@" + std::to_string(res.negotiated_config.fps) + " FPS.";
            return res;
        }
    }

    res.accepted = false;
    res.explanation = "No compatible Windows decoder available for offered Android StreamConfig.";
    return res;
}

} // namespace lightcam::media
