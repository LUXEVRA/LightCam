#pragma once

#include "media/audio/audio_pipeline.hpp"

#include <cstdint>
#include <memory>

namespace lightcam::media {

// Portable A/V synchronization offset tracker & drift monitor.
class AudioVideoSyncController {
public:
    void update_video_pts(uint64_t video_pts_us) noexcept { last_video_pts_us_ = video_pts_us; }
    int64_t compute_audio_offset_us(uint64_t audio_pts_us) noexcept {
        last_offset_us_ = static_cast<int64_t>(audio_pts_us) - static_cast<int64_t>(last_video_pts_us_);
        return last_offset_us_;
    }
    int64_t last_offset_us() const noexcept { return last_offset_us_; }
    bool is_within_tolerance(int64_t max_abs_us = 100000) const noexcept {
        return last_offset_us_ >= -max_abs_us && last_offset_us_ <= max_abs_us;
    }

private:
    uint64_t last_video_pts_us_ = 0;
    int64_t last_offset_us_ = 0;
};

// Actual Windows WASAPI audio playback backend (IMMDeviceEnumerator / IAudioClient / IAudioRenderClient).
// On Linux, compiles cleanly and reports CapabilityState::NotTested.
class WindowsWasapiPlayback final : public IWindowsWasapiPlayback {
public:
    WindowsWasapiPlayback();
    ~WindowsWasapiPlayback() override;

    core::CapabilityState capability_state() const override;
    bool initialize(uint32_t sample_rate_hz, uint16_t channels) override;
    bool submit_audio(const AudioPacket& packet) override;
    void shutdown() override;

    void set_volume(float volume_0_to_1) noexcept;
    void set_muted(bool muted) noexcept;
    bool is_muted() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lightcam::media
