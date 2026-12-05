#pragma once

#include "core/capability_state.hpp"
#include "core/quality_profile.hpp"
#include "core/telemetry.hpp"
#include "media/decoder/video_decoder_interface.hpp"
#include "media/renderer/video_renderer_interface.hpp"
#include "quality_engine/quality_engine.hpp"

#include <cstdint>
#include <string>

namespace lightcam::quality {

// Honest runtime status strictly separating requested settings from actual delivered metrics.
struct RuntimePipelineStatus {
    // Capability vs. active runtime state
    core::CapabilityState decoder_capability_state = core::CapabilityState::NotTested;
    core::CapabilityState renderer_capability_state = core::CapabilityState::NotTested;
    bool hardware_decode_active = false;
    bool software_fallback_active = false;
    bool zero_copy_gpu_render_active = false;

    // Requested vs. Actual (NEVER conflated)
    core::Resolution requested_resolution{0, 0};
    core::Resolution actual_output_resolution{0, 0};
    uint32_t requested_fps = 0;
    double delivered_fps = 0.0;
    double min_fps_1pct = 0.0;

    uint64_t frames_decoded = 0;
    uint64_t frames_presented = 0;
    uint64_t decode_errors = 0;
    uint64_t present_errors = 0;
    uint64_t last_decode_time_us = 0;
    uint64_t last_render_time_us = 0;
    std::string active_backend_summary;
};

// Bridges actual IVideoDecoder + IVideoRenderer runtime state into LightCam.IntelligentQualityEngine.
class RuntimePipelineBridge {
public:
    RuntimePipelineBridge(
        const media::IVideoDecoder& decoder,
        const media::IVideoRenderer& renderer,
        const core::FrameTelemetryTracker& telemetry);

    void set_requested_profile(const core::QualityProfile& profile);
    void update_active_decode_path(bool hardware_active, bool software_fallback, core::Resolution actual_output);

    RuntimePipelineStatus snapshot() const;

private:
    const media::IVideoDecoder& decoder_;
    const media::IVideoRenderer& renderer_;
    const core::FrameTelemetryTracker& telemetry_;

    core::QualityProfile requested_profile_;
    core::Resolution actual_output_res_{0, 0};
    bool hw_decode_active_ = false;
    bool sw_fallback_active_ = false;
};

} // namespace lightcam::quality
