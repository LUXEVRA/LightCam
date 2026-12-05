#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lightcam::diagnostics {

// Strict four-state taxonomy required across all LightCam capability reports.
enum class CapabilityState {
    Detected,     // Reported by OS/API metadata or enumeration
    Verified,     // Actively validated via config/format check or live probe
    Unavailable,  // Confirmed absent or rejected by driver/device
    NotTested     // Could not be probed in current environment or device state
};

inline std::string to_string(CapabilityState state) {
    switch (state) {
        case CapabilityState::Detected:    return "DETECTED";
        case CapabilityState::Verified:    return "VERIFIED";
        case CapabilityState::Unavailable: return "UNAVAILABLE";
        case CapabilityState::NotTested:   return "NOT TESTED";
    }
    return "NOT TESTED";
}

struct WindowsSystemInfo {
    CapabilityState probe_state = CapabilityState::NotTested;
    std::string os_name = "Unknown";
    uint32_t major_version = 0;
    uint32_t minor_version = 0;
    uint32_t build_number = 0;
    std::string architecture = "Unknown";
    std::string cpu_brand = "Unknown";
    uint32_t physical_cores = 0;
    uint32_t logical_threads = 0;
    uint64_t total_ram_mb = 0;
    uint64_t available_ram_mb = 0;
    std::string note;
};

struct MonitorModeInfo {
    std::string output_name;
    uint32_t max_width = 0;
    uint32_t max_height = 0;
    double max_refresh_hz = 0.0;
    bool supports_1080p60 = false;
    bool supports_1440p60 = false;
    bool supports_4k30 = false;
    bool supports_4k60 = false;
};

struct CodecResolutionCheck {
    std::string profile_label; // e.g., "1080p", "1440p", "2160p"
    uint32_t width = 0;
    uint32_t height = 0;
    CapabilityState state = CapabilityState::NotTested;
    uint32_t decoder_config_count = 0;
    std::string detail;
};

struct D3D11CodecDecodeInfo {
    std::string codec_name; // "H.264", "HEVC_MAIN", "HEVC_MAIN10", "AV1"
    CapabilityState profile_state = CapabilityState::NotTested;
    bool nv12_format_supported = false;
    bool p010_format_supported = false;
    std::vector<CodecResolutionCheck> resolution_checks;
    std::string detail;
};

struct MediaFoundationCodecInfo {
    std::string codec_name;  // "H.264", "HEVC", "AV1"
    std::string direction;   // "DECODER" or "ENCODER"
    CapabilityState state = CapabilityState::NotTested;
    uint32_t hardware_mft_count = 0;
    std::vector<std::string> friendly_names;
    std::string detail;
};

struct GpuAdapterInfo {
    uint32_t adapter_index = 0;
    std::string description = "Unknown";
    uint32_t vendor_id = 0;
    uint32_t device_id = 0;
    uint64_t dedicated_vram_mb = 0;
    uint64_t shared_system_mem_mb = 0;
    uint64_t luid_value = 0;
    std::string driver_version = "Unknown";
    std::string d3d11_feature_level = "Unknown";
    bool is_software_adapter = false;
    CapabilityState d3d11_video_probe_state = CapabilityState::NotTested;
    uint32_t total_d3d11_decoder_profiles = 0;
    std::vector<D3D11CodecDecodeInfo> d3d11_decoders;
    std::vector<MediaFoundationCodecInfo> mf_hardware_codecs;
    std::vector<MonitorModeInfo> monitors;
    std::string note;
};

struct AndroidEncoderInfo {
    std::string mime_type;      // "video/avc", "video/hevc", "video/av01"
    std::string codec_label;    // "H.264", "HEVC", "AV1"
    std::string component_name; // e.g., "c2.exynos.h264.encoder"
    bool is_hardware_likely = false;
    CapabilityState state = CapabilityState::NotTested;
    uint32_t max_width = 0;
    uint32_t max_height = 0;
    uint32_t max_fps = 0;
    uint64_t max_bitrate_bps = 0;
    std::string raw_detail;
};

struct AndroidDeviceInfo {
    std::string serial;
    std::string adb_state; // "device", "unauthorized", "offline"
    std::string manufacturer = "Unknown";
    std::string model = "Unknown";
    std::string android_version = "Unknown";
    int api_level = 0;
    uint32_t physical_width = 0;
    uint32_t physical_height = 0;
    uint32_t override_width = 0;
    uint32_t override_height = 0;
    std::vector<double> refresh_rates_hz;
    CapabilityState display_probe_state = CapabilityState::NotTested;
    CapabilityState codec_probe_state = CapabilityState::NotTested;
    std::vector<AndroidEncoderInfo> encoders;
    std::string note;
};

struct AdbProbeResult {
    bool adb_found = false;
    std::string adb_path;
    std::string adb_version;
    CapabilityState probe_state = CapabilityState::NotTested;
    std::vector<AndroidDeviceInfo> devices;
    std::string error_message;
};

struct ProfileAssessment {
    std::string profile_id;
    std::string label;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 0;
    CapabilityState windows_h264_hw = CapabilityState::NotTested;
    CapabilityState windows_hevc_hw = CapabilityState::NotTested;
    CapabilityState windows_av1_hw = CapabilityState::NotTested;
    CapabilityState android_encode = CapabilityState::NotTested;
    std::string resolution_relation; // "Native", "Downscaled", "Upscaled (Non-Native Detail)", "NOT TESTED"
    std::string notes;
};

struct HardwareAuditReport {
    std::string generated_utc;
    std::string tool_version = "0.1.0";
    std::string host_platform;
    bool redacted = false;
    WindowsSystemInfo system_info;
    std::vector<GpuAdapterInfo> gpus;
    AdbProbeResult adb;
    std::vector<ProfileAssessment> profile_matrix;
    std::vector<std::string> warnings;
};

} // namespace lightcam::diagnostics
