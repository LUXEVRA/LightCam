#pragma once

#include "core/capability_state.hpp"
#include "media/framing/packet_protocol.hpp"

#include <cstdint>
#include <string>

namespace lightcam::media {

enum class AudioCodec : uint8_t {
    Unknown = 0,
    Opus    = 1,
    AAC     = 2,
    PCM_S16 = 3,
    PCM_F32 = 4
};

inline std::string to_string(AudioCodec c) {
    switch (c) {
        case AudioCodec::Opus:    return "Opus";
        case AudioCodec::AAC:     return "AAC";
        case AudioCodec::PCM_S16: return "PCM S16LE";
        case AudioCodec::PCM_F32: return "PCM Float32";
        case AudioCodec::Unknown: return "Unknown";
    }
    return "Unknown";
}

struct AudioSyncMetadata {
    uint64_t capture_timestamp_us = 0;
    uint64_t reference_video_timestamp_us = 0;
    int64_t av_sync_offset_us = 0; // Positive = audio ahead of video; negative = audio lagging
    uint32_t drift_ppm = 0;

    int64_t computed_offset_us() const noexcept {
        return static_cast<int64_t>(capture_timestamp_us) -
               static_cast<int64_t>(reference_video_timestamp_us);
    }
};

struct AudioPacket {
    uint64_t sequence_number = 0;
    uint32_t sample_rate_hz = 48000;
    uint16_t channel_count = 2;
    uint32_t frame_samples_per_channel = 960; // e.g., 20 ms at 48 kHz
    AudioCodec codec = AudioCodec::Opus;
    AudioSyncMetadata sync;
    SharedImmutableBuffer payload;

    double duration_ms() const noexcept {
        if (sample_rate_hz == 0) return 0.0;
        return 1000.0 * static_cast<double>(frame_samples_per_channel) / static_cast<double>(sample_rate_hz);
    }
};

// Foundation interface for Android AudioPlaybackCapture / Microphone capture (future milestone).
// Actual audio forwarding is NOT implemented in Milestone 3.
class IAndroidAudioCapture {
public:
    virtual ~IAndroidAudioCapture() = default;
    virtual core::CapabilityState capability_state() const = 0;
    virtual bool start(uint32_t sample_rate_hz, uint16_t channels) = 0;
    virtual void stop() = 0;
};

// Foundation interface for Windows WASAPI playback (future milestone).
// Actual audio playback is NOT implemented in Milestone 3.
class IWindowsWasapiPlayback {
public:
    virtual ~IWindowsWasapiPlayback() = default;
    virtual core::CapabilityState capability_state() const = 0;
    virtual bool initialize(uint32_t sample_rate_hz, uint16_t channels) = 0;
    virtual bool submit_audio(const AudioPacket& packet) = 0;
    virtual void shutdown() = 0;
};

} // namespace lightcam::media
