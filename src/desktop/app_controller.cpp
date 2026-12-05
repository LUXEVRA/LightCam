#include "app_controller.hpp"

#include <sstream>

namespace lightcam::desktop {

LightCamAppController::LightCamAppController(
    std::shared_ptr<transport::IAdbProcessRunner> adb_runner,
    std::shared_ptr<transport::IStreamSocket> adb_socket,
    std::shared_ptr<transport::ITlsProvider> tls_provider)
    : preview_queue_({8, media::PreviewDeliveryPolicy::LowLatency, 100000}, pipe_telemetry_),
      rec_queue_({128, 96}, pipe_telemetry_),
      adb_transport_(transport::AdbTransportConfig{}, std::move(adb_runner), std::move(adb_socket)),
      wireless_transport_(transport::WirelessConfig{}, std::move(tls_provider)),
      mkv_muxer_(std::make_shared<recording::MkvPassthroughMuxer>()),
      rec_coordinator_(rec_queue_, pipe_telemetry_, mkv_muxer_) {}

std::vector<transport::DiscoveredEndpoint> LightCamAppController::refresh_usb_devices() {
    session_sm_.transition_to(core::SessionState::Discovering);
    auto devs = adb_transport_.discover_endpoints();
    session_sm_.transition_to(core::SessionState::Idle);
    return devs;
}

std::vector<transport::DiscoveredEndpoint> LightCamAppController::wireless_devices() {
    return wireless_transport_.discover_endpoints();
}

bool LightCamAppController::register_lan_beacon(const std::string& raw_beacon) {
    const auto parsed = transport::parse_lan_beacon(raw_beacon, false);
    if (!parsed.has_value()) return false;
    transport::DiscoveredEndpoint ep;
    ep.id = parsed->device_id;
    ep.display_name = parsed->display_name;
    ep.address = parsed->lan_ip + ":" + std::to_string(parsed->tls_port);
    ep.mode = transport::TransportMode::WirelessLan;
    return wireless_transport_.register_discovered_peer(ep);
}

transport::TransportStatus LightCamAppController::connect_usb_device(const std::string& serial) {
    session_sm_.reset();
    session_sm_.transition_to(core::SessionState::DeviceSelected);
    session_sm_.transition_to(core::SessionState::Connecting);

    const auto st = adb_transport_.connect(serial);
    if (!st.ok) {
        session_sm_.transition_to(core::SessionState::Error, st.message);
        return st;
    }
    active_device_id_ = serial;
    session_sm_.transition_to(core::SessionState::StartingEngine);
    session_sm_.transition_to(core::SessionState::Streaming);
    return st;
}

void LightCamAppController::disconnect_active_session() {
    if (rec_coordinator_.session().active) {
        rec_coordinator_.notify_producer_stopped();
        rec_coordinator_.stop_session();
    }
    adb_transport_.disconnect();
    wireless_transport_.disconnect();
    active_device_id_.clear();
    if (session_sm_.current() != core::SessionState::Idle) {
        if (!session_sm_.transition_to(core::SessionState::Stopping).allowed) {
            session_sm_.reset();
        } else {
            session_sm_.transition_to(core::SessionState::Idle);
        }
    }
}

void LightCamAppController::set_pipeline_capabilities(const core::PipelineCapabilities& caps) {
    caps_ = caps;
    evaluate_current_quality();
}

void LightCamAppController::set_optimization_mode(quality::OptimizationMode mode) {
    active_mode_ = mode;
    evaluate_current_quality();
}

void LightCamAppController::set_abr_policy(quality::AbrPolicy policy) {
    active_abr_policy_ = policy;
}

quality::QualityDecision LightCamAppController::evaluate_current_quality(core::Orientation orientation) {
    quality::QualityRequest req;
    req.mode = active_mode_;
    req.orientation = orientation;
    last_decision_ = quality_engine_.decide(caps_, req);
    return last_decision_;
}

void LightCamAppController::set_audio_volume(float vol_0_to_1) { wasapi_.set_volume(vol_0_to_1); }
void LightCamAppController::set_audio_muted(bool muted) { wasapi_.set_muted(muted); }

recording::MuxerStatus LightCamAppController::start_mkv_recording(
    const std::string& output_path, uint32_t width, uint32_t height) {
    recording::RecordingMetadata meta;
    meta.container = recording::RecordingContainer::MKV;
    meta.output_path = output_path;
    meta.video_codec = media::PacketCodecId::H264;
    meta.width = width;
    meta.height = height;
    meta.video_codec_config = media::make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x67, 0x42});
    return rec_coordinator_.start_session("desktop_rec", meta);
}

recording::RecordingIntegrityReport LightCamAppController::stop_recording() {
    rec_coordinator_.notify_producer_stopped();
    return rec_coordinator_.stop_session();
}

obs::VirtualCameraStatus LightCamAppController::virtual_camera_status() const {
    return obs::probe_windows_virtual_camera();
}

std::vector<obs::RecordingPreset> LightCamAppController::recording_presets() const {
    return obs::default_creator_recording_presets();
}

bool LightCamAppController::capture_screenshot_bmp(
    const std::string& path, uint32_t w, uint32_t h, const uint8_t* rgb24) {
    return obs::save_screenshot_bmp(path, w, h, rgb24);
}

transport::TransportStatus LightCamAppController::begin_wireless_pairing(
    const std::string& dev_id, std::string& out_nonce) {
    return wireless_transport_.begin_pairing(dev_id, out_nonce);
}

transport::TransportStatus LightCamAppController::complete_wireless_pairing(
    const std::string& dev_id, const std::string& nonce, const std::string& resp,
    const std::string& fp, bool oob_confirmed) {
    return wireless_transport_.complete_pairing(dev_id, nonce, resp, fp, oob_confirmed);
}

bool LightCamAppController::revoke_wireless_device(const std::string& dev_id) {
    return wireless_transport_.revoke_trusted_device(dev_id);
}

DashboardViewModel LightCamAppController::dashboard_snapshot() const {
    DashboardViewModel vm;
    const auto p_snap = pipe_telemetry_.snapshot();
    const auto perf = perf_tracker_.snapshot();
    const auto net = net_estimator_.report();

    vm.session_state = core::to_string(session_sm_.current());
    vm.active_device = active_device_id_.empty() ? "None" : active_device_id_;
    vm.active_transport = (wireless_transport_.state() == transport::TransportConnectionState::Connected)
        ? "Wireless LAN (TLS)" : "USB (ADB)";
    vm.quality_mode = quality::to_string(active_mode_);
    vm.abr_policy = quality::to_string(active_abr_policy_);
    vm.quality_explanation = last_decision_.explanation;

    vm.requested_res = last_decision_.valid ? last_decision_.selected_profile.resolution.to_string() : "Unselected";
    vm.actual_res = vm.requested_res;
    vm.requested_fps = last_decision_.valid ? last_decision_.selected_profile.fps : 0;
    vm.delivered_fps = perf.average_fps;
    vm.target_bitrate_mbps = last_decision_.recommended_bitrate_mbps;
    vm.measured_throughput_mbps = net.smoothed_throughput_mbps;
    vm.measured_rtt_ms = net.smoothed_rtt_ms;

    vm.processing_drops = p_snap.preview_processing_drops;
    vm.stale_discards = p_snap.preview_stale_discarded;
    vm.recording_active = rec_coordinator_.session().active;
    vm.recording_integrity = recording::to_string(rec_coordinator_.session().final_report.status);
    vm.audio_muted = wasapi_.is_muted();
    vm.av_sync_offset_us = av_sync_.last_offset_us();
    vm.tls_encrypted = wireless_transport_.security_status().is_encrypted;
    vm.virtual_camera_status = obs::probe_windows_virtual_camera().detail;
    return vm;
}

std::string LightCamAppController::export_redacted_diagnostics_summary() const {
    const auto vm = dashboard_snapshot();
    std::ostringstream oss;
    oss << "LightCam Diagnostics Bundle (Redacted)\n"
        << "SessionState: " << vm.session_state << "\n"
        << "Transport: " << vm.active_transport << "\n"
        << "QualityMode: " << vm.quality_mode << " | ABR: " << vm.abr_policy << "\n"
        << "Requested: " << vm.requested_res << "@" << vm.requested_fps << " FPS | Delivered FPS: " << vm.delivered_fps << "\n"
        << "Drops (Error/Stale): " << vm.processing_drops << " / " << vm.stale_discards << "\n"
        << "Recording Integrity: " << vm.recording_integrity << "\n"
        << "Virtual Camera: " << vm.virtual_camera_status << "\n";
    return oss.str();
}

} // namespace lightcam::desktop
