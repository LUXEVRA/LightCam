#include "mkv_passthrough_muxer.hpp"

#include <algorithm>
#include <cstring>

namespace lightcam::recording {
namespace {

void append_be_uint(std::vector<uint8_t>& out, uint64_t v, size_t byte_count) {
    for (size_t i = 0; i < byte_count; ++i) {
        out.push_back(static_cast<uint8_t>((v >> ((byte_count - 1 - i) * 8)) & 0xFFU));
    }
}

void append_ebml_size(std::vector<uint8_t>& out, uint64_t size) {
    if (size < 0x7FU) {
        out.push_back(static_cast<uint8_t>(0x80U | size));
    } else if (size < 0x3FFFU) {
        out.push_back(static_cast<uint8_t>(0x40U | ((size >> 8) & 0x3FU)));
        out.push_back(static_cast<uint8_t>(size & 0xFFU));
    } else if (size < 0x1FFFFFU) {
        out.push_back(static_cast<uint8_t>(0x20U | ((size >> 16) & 0x1FU)));
        out.push_back(static_cast<uint8_t>((size >> 8) & 0xFFU));
        out.push_back(static_cast<uint8_t>(size & 0xFFU));
    } else {
        out.push_back(static_cast<uint8_t>(0x10U | ((size >> 24) & 0x0FU)));
        out.push_back(static_cast<uint8_t>((size >> 16) & 0xFFU));
        out.push_back(static_cast<uint8_t>((size >> 8) & 0xFFU));
        out.push_back(static_cast<uint8_t>(size & 0xFFU));
    }
}

void append_id(std::vector<uint8_t>& out, uint32_t id) {
    if (id <= 0xFFU) append_be_uint(out, id, 1);
    else if (id <= 0xFFFFU) append_be_uint(out, id, 2);
    else if (id <= 0xFFFFFFU) append_be_uint(out, id, 3);
    else append_be_uint(out, id, 4);
}

void append_element(std::vector<uint8_t>& out, uint32_t id, const std::vector<uint8_t>& body) {
    append_id(out, id);
    append_ebml_size(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
}

void append_uint_element(std::vector<uint8_t>& out, uint32_t id, uint64_t value) {
    size_t n = 1;
    uint64_t tmp = value;
    while (tmp > 0xFFU && n < 8) {
        tmp >>= 8;
        ++n;
    }
    std::vector<uint8_t> body;
    append_be_uint(body, value, n);
    append_element(out, id, body);
}

void append_str_element(std::vector<uint8_t>& out, uint32_t id, const std::string& s) {
    std::vector<uint8_t> body(s.begin(), s.end());
    append_element(out, id, body);
}

// Splits an Annex-B bitstream (00 00 01 or 00 00 00 01 start codes) into raw NAL units.
std::vector<std::vector<uint8_t>> split_annexb_nals(const uint8_t* data, size_t size) {
    std::vector<std::vector<uint8_t>> nals;
    if (!data || size < 3) return nals;

    std::vector<std::pair<size_t, size_t>> starts; // (start_code_pos, nal_payload_pos)
    for (size_t i = 0; i + 2 < size; ++i) {
        if (data[i] == 0x00 && data[i + 1] == 0x00) {
            if (data[i + 2] == 0x01) {
                starts.emplace_back(i, i + 3);
                i += 2;
            } else if (i + 3 < size && data[i + 2] == 0x00 && data[i + 3] == 0x01) {
                starts.emplace_back(i, i + 4);
                i += 3;
            }
        }
    }

    for (size_t idx = 0; idx < starts.size(); ++idx) {
        const size_t nal_start = starts[idx].second;
        const size_t nal_end = (idx + 1 < starts.size()) ? starts[idx + 1].first : size;
        if (nal_end > nal_start) {
            nals.emplace_back(data + nal_start, data + nal_end);
        }
    }
    return nals;
}

// Builds an ISO/IEC 14496-15 AVCDecoderConfigurationRecord (CodecPrivate) from Annex-B SPS/PPS.
std::vector<uint8_t> build_avcc_from_annexb(const std::vector<uint8_t>& cfg) {
    if (cfg.size() >= 7 && cfg[0] == 0x01) {
        return cfg; // Already AVCC format
    }
    const auto nals = split_annexb_nals(cfg.data(), cfg.size());
    std::vector<std::vector<uint8_t>> sps_list;
    std::vector<std::vector<uint8_t>> pps_list;
    for (const auto& n : nals) {
        if (n.empty()) continue;
        const uint8_t nalu_type = n[0] & 0x1FU;
        if (nalu_type == 7) sps_list.push_back(n);
        else if (nalu_type == 8) pps_list.push_back(n);
    }
    if (sps_list.empty() || sps_list[0].size() < 4) {
        return cfg; // Fallback if no full SPS present
    }

    std::vector<uint8_t> avcc;
    avcc.push_back(0x01);           // configurationVersion
    avcc.push_back(sps_list[0][1]); // AVCProfileIndication
    avcc.push_back(sps_list[0][2]); // profile_compatibility
    avcc.push_back(sps_list[0][3]); // AVCLevelIndication
    avcc.push_back(0xFF);           // lengthSizeMinusOne = 3 (4-byte length prefix)
    avcc.push_back(static_cast<uint8_t>(0xE0U | (sps_list.size() & 0x1FU)));
    for (const auto& s : sps_list) {
        append_be_uint(avcc, s.size(), 2);
        avcc.insert(avcc.end(), s.begin(), s.end());
    }
    avcc.push_back(static_cast<uint8_t>(pps_list.size() & 0xFFU));
    for (const auto& p : pps_list) {
        append_be_uint(avcc, p.size(), 2);
        avcc.insert(avcc.end(), p.begin(), p.end());
    }
    return avcc;
}

// Converts Annex-B video frame bytes to 4-byte length-prefixed AVCC format required by Matroska V_MPEG4/ISO/AVC.
std::vector<uint8_t> convert_annexb_frame_to_avcc(const std::vector<uint8_t>& frame) {
    const auto nals = split_annexb_nals(frame.data(), frame.size());
    if (nals.empty()) {
        return frame; // Already length-prefixed or non-Annex-B
    }
    std::vector<uint8_t> out;
    out.reserve(frame.size() + nals.size() * 4);
    for (const auto& n : nals) {
        if (n.empty()) continue;
        const uint8_t nalu_type = n[0] & 0x1FU;
        // Skip redundant SPS/PPS/AUD in frame payload when already carried in CodecPrivate
        if (nalu_type == 7 || nalu_type == 8 || nalu_type == 9) continue;
        append_be_uint(out, n.size(), 4);
        out.insert(out.end(), n.begin(), n.end());
    }
    return out;
}

std::string mkv_video_codec_id(media::PacketCodecId c) {
    switch (c) {
        case media::PacketCodecId::H264: return "V_MPEG4/ISO/AVC";
        case media::PacketCodecId::HEVC: return "V_MPEGH/ISO/HEVC";
        case media::PacketCodecId::AV1:  return "V_AV1";
        default:                         return "V_MPEG4/ISO/AVC";
    }
}

} // namespace

MuxerStatus MkvPassthroughMuxer::open(const RecordingMetadata& metadata) {
    if (open_) {
        return {false, "MkvPassthroughMuxer is already open."};
    }
    if (metadata.container != RecordingContainer::MKV) {
        return {false, "MkvPassthroughMuxer supports MKV container only (MP4 requires LGPL FFmpeg libavformat)."};
    }
    const auto val = validate_recording_metadata(metadata);
    if (!val.sufficient_for_muxing) {
        return {false, "MkvPassthroughMuxer rejected incomplete recording metadata."};
    }

    file_.open(metadata.output_path, std::ios::binary | std::ios::trunc);
    if (!file_) {
        return {false, "Failed to open MKV output file: " + metadata.output_path};
    }

    meta_ = metadata;
    has_first_pts_ = false;
    first_pts_us_ = 0;
    bytes_written_ = 0;
    packets_written_ = 0;

    std::vector<uint8_t> ebml_body;
    append_uint_element(ebml_body, 0x4286, 1);
    append_uint_element(ebml_body, 0x42F7, 1);
    append_uint_element(ebml_body, 0x42F2, 4);
    append_uint_element(ebml_body, 0x42F3, 8);
    append_str_element(ebml_body, 0x4282, "matroska");
    append_uint_element(ebml_body, 0x4287, 4);
    append_uint_element(ebml_body, 0x4285, 2);

    std::vector<uint8_t> header_bytes;
    append_element(header_bytes, 0x1A45DFA3U, ebml_body);

    // Segment with unknown streaming size
    append_id(header_bytes, 0x18538067U);
    header_bytes.insert(header_bytes.end(), {0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});

    std::vector<uint8_t> info_body;
    append_uint_element(info_body, 0x2AD7B1U, 1000000ULL);
    append_str_element(info_body, 0x4D80U, "LightCam Native MKV Muxer");
    append_str_element(info_body, 0x5741U, "LightCam");
    append_element(header_bytes, 0x1549A966U, info_body);

    std::vector<uint8_t> video_settings;
    append_uint_element(video_settings, 0xB0U, metadata.width);
    append_uint_element(video_settings, 0xBAU, metadata.height);

    std::vector<uint8_t> track1;
    append_uint_element(track1, 0xD7U, 1);
    append_uint_element(track1, 0x73C5U, 1);
    append_uint_element(track1, 0x83U, 1);
    append_str_element(track1, 0x86U, mkv_video_codec_id(metadata.video_codec));
    if (metadata.video_codec_config && !metadata.video_codec_config->empty()) {
        const auto codec_priv = (metadata.video_codec == media::PacketCodecId::H264)
            ? build_avcc_from_annexb(*metadata.video_codec_config)
            : *metadata.video_codec_config;
        append_element(track1, 0x63A2U, codec_priv);
    }
    append_element(track1, 0xE0U, video_settings);

    std::vector<uint8_t> tracks_body;
    append_element(tracks_body, 0xAEU, track1);
    append_element(header_bytes, 0x1654AE6BU, tracks_body);

    file_.write(reinterpret_cast<const char*>(header_bytes.data()), static_cast<std::streamsize>(header_bytes.size()));
    if (!file_) {
        file_.close();
        return {false, "Failed writing MKV EBML/Tracks header."};
    }

    bytes_written_ += header_bytes.size();
    open_ = true;
    return {true, "MkvPassthroughMuxer opened: " + metadata.output_path};
}

MuxerStatus MkvPassthroughMuxer::write_packet(const media::MediaPacket& packet) {
    if (!open_ || !file_) {
        return {false, "MkvPassthroughMuxer is not open."};
    }
    if (!packet.payload || packet.payload->empty()) {
        return {true, {}};
    }

    const std::vector<uint8_t> block_payload = (meta_.video_codec == media::PacketCodecId::H264)
        ? convert_annexb_frame_to_avcc(*packet.payload)
        : *packet.payload;
    if (block_payload.empty()) {
        return {true, {}}; // Config-only NALUs already placed in CodecPrivate
    }

    if (!has_first_pts_) {
        first_pts_us_ = packet.header.monotonic_timestamp_us;
        has_first_pts_ = true;
    }
    const uint64_t rel_ms = (packet.header.monotonic_timestamp_us >= first_pts_us_)
        ? ((packet.header.monotonic_timestamp_us - first_pts_us_) / 1000ULL)
        : 0ULL;

    std::vector<uint8_t> simple_block;
    simple_block.reserve(4 + block_payload.size());
    simple_block.push_back(0x81U); // Track 1
    simple_block.push_back(0x00U);
    simple_block.push_back(0x00U);
    simple_block.push_back(packet.header.is_keyframe() ? 0x80U : 0x00U);
    simple_block.insert(simple_block.end(), block_payload.begin(), block_payload.end());

    std::vector<uint8_t> cluster_body;
    append_uint_element(cluster_body, 0xE7U, rel_ms);
    append_element(cluster_body, 0xA3U, simple_block);

    std::vector<uint8_t> cluster_wire;
    append_element(cluster_wire, 0x1F43B675U, cluster_body);

    file_.write(reinterpret_cast<const char*>(cluster_wire.data()), static_cast<std::streamsize>(cluster_wire.size()));
    if (!file_) {
        return {false, "Disk write error in MkvPassthroughMuxer."};
    }

    bytes_written_ += cluster_wire.size();
    ++packets_written_;
    return {true, {}};
}

MuxerStatus MkvPassthroughMuxer::finalize() {
    if (!open_) {
        return {false, "MkvPassthroughMuxer is not open."};
    }
    file_.flush();
    const bool ok = static_cast<bool>(file_);
    file_.close();
    open_ = false;
    return ok ? MuxerStatus{true, "MKV recording finalized cleanly (" + std::to_string(bytes_written_) + " bytes)."}
              : MuxerStatus{false, "Failed flushing MKV recording to disk."};
}

void MkvPassthroughMuxer::abort() {
    if (file_.is_open()) {
        file_.close();
    }
    open_ = false;
}

} // namespace lightcam::recording
