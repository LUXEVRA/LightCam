#pragma once

#include "core/hardware_capabilities.hpp"
#include "core/telemetry.hpp"
#include "media/decoder/video_decoder_interface.hpp"
#include "media/framing/stream_config.hpp"
#include "media/queues/media_branch_queues.hpp"
#include "media/renderer/video_renderer_interface.hpp"
#include "quality_engine/runtime_pipeline_bridge.hpp"
#include "transport/transport_interfaces.hpp"

#include <cstdint>
#include <string>

namespace lightcam::integration {

struct SessionStepStats {
    size_t packets_received = 0;
    bool stream_config_applied = false;
    bool stream_config_ack_sent = false;
    size_t frames_decoded = 0;
    size_t frames_rendered = 0;
    std::string last_event;
};

// Connects the Android companion sender stream (LCMP v1.1 StreamConfig + Video/Audio packets)
// through LightCam.Transport -> MediaPipelineFanout -> IVideoDecoder -> IVideoRenderer -> RuntimePipelineBridge.
class AndroidWindowsSession {
public:
    AndroidWindowsSession(
        transport::ITransportAdapter& transport,
        media::MediaPipelineFanout& fanout,
        media::PreviewFrameQueue& preview_queue,
        media::IVideoDecoder& decoder,
        media::IVideoRenderer& renderer,
        core::FrameTelemetryTracker& perf_tracker,
        quality::RuntimePipelineBridge& bridge,
        core::WindowsDecodeCapabilities windows_caps);

    // Signals the Android sender that the Windows receiver transport is ready for StreamConfig.
    bool send_receiver_ready(uint64_t now_monotonic_us);

    // Polls transport, handles StreamConfig negotiation & decoder init, sends StreamConfigAck,
    // and renders next preview frame.
    SessionStepStats poll_and_process_once(uint64_t now_monotonic_us);

    bool has_active_stream_config() const noexcept { return config_negotiated_; }
    const media::StreamConfigV11& active_config() const noexcept { return active_config_; }

private:
    transport::ITransportAdapter& transport_;
    media::MediaPipelineFanout& fanout_;
    media::PreviewFrameQueue& preview_queue_;
    media::IVideoDecoder& decoder_;
    media::IVideoRenderer& renderer_;
    core::FrameTelemetryTracker& perf_tracker_;
    quality::RuntimePipelineBridge& bridge_;
    core::WindowsDecodeCapabilities windows_caps_;

    bool config_negotiated_ = false;
    media::StreamConfigV11 active_config_;
    uint64_t last_render_ts_us_ = 0;
    uint64_t control_seq_ = 0;
};

} // namespace lightcam::integration
