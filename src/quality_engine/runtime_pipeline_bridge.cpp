#include "runtime_pipeline_bridge.hpp"

namespace lightcam::quality {

RuntimePipelineBridge::RuntimePipelineBridge(
    const media::IVideoDecoder& decoder,
    const media::IVideoRenderer& renderer,
    const core::FrameTelemetryTracker& telemetry)
    : decoder_(decoder),
      renderer_(renderer),
      telemetry_(telemetry) {}

void RuntimePipelineBridge::set_requested_profile(const core::QualityProfile& profile) {
    requested_profile_ = profile;
}

void RuntimePipelineBridge::update_active_decode_path(
    bool hardware_active,
    bool software_fallback,
    core::Resolution actual_output) {
    hw_decode_active_ = hardware_active;
    sw_fallback_active_ = software_fallback;
    actual_output_res_ = actual_output;
}

RuntimePipelineStatus RuntimePipelineBridge::snapshot() const {
    RuntimePipelineStatus st;
    const auto dec_tel = decoder_.telemetry();
    const auto ren_tel = renderer_.telemetry();
    const auto perf = telemetry_.snapshot();

    st.decoder_capability_state = decoder_.capability_state();
    st.renderer_capability_state = renderer_.capability_state();
    st.hardware_decode_active = hw_decode_active_;
    st.software_fallback_active = sw_fallback_active_;
    st.zero_copy_gpu_render_active = renderer_.supports_zero_copy_gpu_surfaces();

    st.requested_resolution = requested_profile_.resolution;
    st.actual_output_resolution = actual_output_res_;
    st.requested_fps = requested_profile_.fps;
    // Strictly measured delivered FPS — NEVER substitutes requested_fps.
    st.delivered_fps = perf.average_fps;
    st.min_fps_1pct = perf.min_fps_1pct;

    st.frames_decoded = dec_tel.frames_decoded;
    st.frames_presented = ren_tel.frames_presented;
    st.decode_errors = dec_tel.decode_errors;
    st.present_errors = ren_tel.present_errors;
    st.last_decode_time_us = dec_tel.last_decode_time_us;
    st.last_render_time_us = ren_tel.last_render_time_us;

    st.active_backend_summary =
        "Decoder=" + media::to_string(decoder_.backend_type()) +
        " (" + core::to_string(st.decoder_capability_state) +
        (st.hardware_decode_active ? ", HW Active" : (st.software_fallback_active ? ", SW Fallback" : ", Idle")) +
        ") | Renderer=" + media::to_string(renderer_.backend_type()) +
        " (" + core::to_string(st.renderer_capability_state) + ")";
    return st;
}

} // namespace lightcam::quality
