#pragma once

#include "recording/recording_coordinator.hpp"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace lightcam::recording {

// Real, production-ready portable C++20 Matroska (EBML/.mkv) stream-copy passthrough muxer.
// Writes standards-compliant Matroska containers (EBML Header, Segment, Info, Tracks with
// CodecPrivate SPS/PPS/VPS, and Clusters with SimpleBlocks) with zero video re-encoding
// and zero GPL dependencies.
class MkvPassthroughMuxer final : public IRecordingMuxer {
public:
    MkvPassthroughMuxer() = default;
    ~MkvPassthroughMuxer() override { abort(); }

    std::string muxer_name() const override { return "LightCam Native Matroska (MKV) Passthrough Muxer"; }
    bool is_production_backend() const override { return true; }

    MuxerStatus open(const RecordingMetadata& metadata) override;
    MuxerStatus write_packet(const media::MediaPacket& packet) override;
    MuxerStatus finalize() override;
    void abort() override;

    uint64_t bytes_written() const noexcept { return bytes_written_; }
    uint64_t packets_written() const noexcept { return packets_written_; }

private:
    std::ofstream file_;
    RecordingMetadata meta_;
    bool open_ = false;
    bool has_first_pts_ = false;
    uint64_t first_pts_us_ = 0;
    uint64_t bytes_written_ = 0;
    uint64_t packets_written_ = 0;
};

} // namespace lightcam::recording
