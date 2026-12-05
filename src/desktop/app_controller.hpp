#pragma once

#include "core/hardware_capabilities.hpp"
#include "core/quality_profile.hpp"
#include "core/session_state.hpp"
#include "core/telemetry.hpp"
#include "media/audio/win_wasapi_playback.hpp"
#include "media/decoder/win_mf_d3d11_decoder.hpp"
#include "media/queues/media_branch_queues.hpp"
#include "media/renderer/win_d3d11_renderer.hpp"
#include "media/telemetry/pipeline_telemetry.hpp"
#include "obs/obs_creator_tools.hpp"
#include "quality_engine/abr_controller.hpp"
#include "quality_engine/quality_engine.hpp"
#include "quality_engine/runtime_pipeline_bridge.hpp"
#include "recording/mkv_passthrough_muxer.hpp"
#include "recording/recording_coordinator.hpp"
#include "transport/adb_transport.hpp"
#include "transport/lan_discovery.hpp"
#include "transport/network_quality_estimator.hpp"
#include "transport/wireless_transport.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lightcam::desktop {

struct DashboardViewModel {
    std::string session_state;
    std::string active_device;
    std::string active_transport;
    std::string quality_mode;
    std::string abr_policy;
    std::string quality_explanation;

    std::string requested_res;
    std::string actual_res;
    uint32_t requested_fps = 0;
    double delivered_fps = 0.0;
    double target_bitrate_mbps = 0.0;
    double measured_throughput_mbps = 0.0;
    double measured_rtt_ms = 0.0;

    uint64_t processing_drops = 0;
    uint64_t stale_discards = 0;
    bool recording_active = false;
    std::string recording_integrity;
    bool audio_muted = false;
    int64_t av_sync_offset_us = 0;
    bool tls_encrypted = false;
    std::string virtual_camera_status;
};

// Complete portable MVVM controller driving all 11 LightCam Desktop UI sections.
class LightCamAppController {
public:
    LightCamAppController(
        std::shared_ptr<transport::IAdbProcessRunner> adb_runner,
        std::shared_ptr<transport::IStreamSocket> adb_socket,
        std::shared_ptr<transport::ITlsProvider> tls_provider);

    // 1. Device Manager
    std::vector<transport::DiscoveredEndpoint> refresh_usb_devices();
    std::vector<transport::DiscoveredEndpoint> wireless_devices();
    bool register_lan_beacon(const std::string& raw_beacon);

    // 2. Session & Mirroring
    transport::TransportStatus connect_usb_device(const std::string& serial);
    void disconnect_active_session();
    core::SessionState session_state() const noexcept { return session_sm_.current(); }

    // 3. Video Quality (6 profiles + Native + Custom + 5 modes + 4 ABR policies)
    void set_pipeline_capabilities(const core::PipelineCapabilities& caps);
    void set_optimization_mode(quality::OptimizationMode mode);
    void set_abr_policy(quality::AbrPolicy policy);
    quality::QualityDecision evaluate_current_quality(core::Orientation orientation = core::Orientation::Landscape);

    // 4. Audio Controls
    void set_audio_volume(float vol_0_to_1);
    void set_audio_muted(bool muted);
    bool is_audio_muted() const noexcept { return wasapi_.is_muted(); }

    // 5. Recording Studio (real MKV passthrough muxer + producer-stop drain barrier)
    recording::MuxerStatus start_mkv_recording(const std::string& output_path, uint32_t width, uint32_t height);
    recording::RecordingIntegrityReport stop_recording();

    // 6. OBS & Creator Tools
    obs::VirtualCameraStatus virtual_camera_status() const;
    std::vector<obs::RecordingPreset> recording_presets() const;
    bool capture_screenshot_bmp(const std::string& path, uint32_t w, uint32_t h, const uint8_t* rgb24);

    // 7. Wireless Pairing
    transport::TransportStatus begin_wireless_pairing(const std::string& dev_id, std::string& out_nonce);
    transport::TransportStatus complete_wireless_pairing(
        const std::string& dev_id, const std::string& nonce, const std::string& resp,
        const std::string& fp, bool oob_confirmed);
    bool revoke_wireless_device(const std::string& dev_id);

    // 8. Performance Dashboard & Diagnostics
    DashboardViewModel dashboard_snapshot() const;
    std::string export_redacted_diagnostics_summary() const;

    media::RecordingPacketQueue& recording_queue() noexcept { return rec_queue_; }
    media::PreviewFrameQueue& preview_queue() noexcept { return preview_queue_; }
    media::PipelineTelemetry& pipeline_telemetry() noexcept { return pipe_telemetry_; }

private:
    core::SessionStateMachine session_sm_;
    core::PipelineCapabilities caps_;
    quality::IntelligentQualityEngine quality_engine_;
    quality::OptimizationMode active_mode_ = quality::OptimizationMode::AutoQuality;
    quality::AbrPolicy active_abr_policy_ = quality::AbrPolicy::Balanced;
    quality::QualityDecision last_decision_;

    media::PipelineTelemetry pipe_telemetry_;
    media::PreviewFrameQueue preview_queue_;
    media::RecordingPacketQueue rec_queue_;
    core::FrameTelemetryTracker perf_tracker_;
    media::WindowsWasapiPlayback wasapi_;
    media::AudioVideoSyncController av_sync_;

    transport::AdbTransportBridge adb_transport_;
    transport::WirelessTransportManager wireless_transport_;
    transport::NetworkQualityEstimator net_estimator_;

    std::shared_ptr<recording::MkvPassthroughMuxer> mkv_muxer_;
    recording::RecordingCoordinator rec_coordinator_;

    std::string active_device_id_;
};

} // namespace lightcam::desktop
