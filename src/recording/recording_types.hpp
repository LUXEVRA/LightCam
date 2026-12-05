#pragma once

#include "media/framing/packet_protocol.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lightcam::recording {

enum class RecordingContainer {
    MP4,
    MKV
};

inline std::string to_string(RecordingContainer c) {
    return c == RecordingContainer::MKV ? "MKV" : "MP4";
}

enum class IntegrityStatus {
    InProgress,
    CompleteVerified,
    IncompleteCorrupted,
    AbortedError
};

inline std::string to_string(IntegrityStatus s) {
    switch (s) {
        case IntegrityStatus::InProgress:          return "InProgress";
        case IntegrityStatus::CompleteVerified:    return "CompleteVerified";
        case IntegrityStatus::IncompleteCorrupted: return "IncompleteCorrupted";
        case IntegrityStatus::AbortedError:        return "AbortedError";
    }
    return "AbortedError";
}

// Required stream configuration & container metadata before real MP4/MKV muxing.
struct RecordingMetadata {
    RecordingContainer container = RecordingContainer::MKV;
    std::string output_path;

    // Video stream metadata
    media::PacketCodecId video_codec = media::PacketCodecId::Unknown;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t timebase_num = 1;
    uint32_t timebase_den = 1000000; // Microseconds by default
    uint64_t default_frame_duration_us = 0;
    bool has_b_frames_requiring_dts = false;
    bool dts_available = false;
    media::SharedImmutableBuffer video_codec_config; // SPS/PPS/VPS extradata

    // Optional audio stream metadata
    bool has_audio = false;
    media::PacketCodecId audio_codec = media::PacketCodecId::Unknown;
    uint32_t audio_sample_rate_hz = 0;
    uint16_t audio_channels = 0;
    uint64_t audio_sample_duration_us = 0;
};

struct MetadataValidationResult {
    bool sufficient_for_muxing = false;
    std::vector<std::string> missing_fields;
    std::vector<std::string> warnings;
};

struct RecordingIntegrityReport {
    IntegrityStatus status = IntegrityStatus::InProgress;
    uint64_t packets_processed = 0;
    uint64_t keyframes_seen = 0;
    uint64_t sequence_gaps = 0;
    uint64_t out_of_order_packets = 0;
    uint64_t timestamp_regressions = 0;
    uint64_t queue_overflow_events = 0;
    uint64_t muxer_write_errors = 0;
    bool backpressure_observed = false;
    std::string summary;
};

// Strictly validates whether metadata is sufficient for valid MP4/MKV stream-copy muxing.
// Prevents generating invalid/unplayable container files when required codec/timing data is absent.
MetadataValidationResult validate_recording_metadata(const RecordingMetadata& meta);

} // namespace lightcam::recording
