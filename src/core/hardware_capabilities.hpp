#pragma once

#include "capability_state.hpp"
#include "quality_profile.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lightcam::core {

enum class VideoCodec {
    H264,
    HEVC,
    AV1
};

inline std::string to_string(VideoCodec c) {
    switch (c) {
        case VideoCodec::H264: return "H.264";
        case VideoCodec::HEVC: return "HEVC";
        case VideoCodec::AV1:  return "AV1";
    }
    return "H.264";
}

enum class ColorSpace {
    BT601,
    BT709
};

inline std::string to_string(ColorSpace cs) {
    return cs == ColorSpace::BT709 ? "BT.709" : "BT.601";
}

enum class ColorRange {
    Limited, // Studio/Video range (Y: 16..235, UV: 16..240)
    Full     // PC/Full range (Y: 0..255, UV: 0..255)
};

inline std::string to_string(ColorRange cr) {
    return cr == ColorRange::Full ? "Full" : "Limited";
}

enum class TransportKind {
    UsbAdb,
    UsbAoaExperimental,
    WifiLan,
    Unknown
};

inline std::string to_string(TransportKind t) {
    switch (t) {
        case TransportKind::UsbAdb:             return "USB (ADB)";
        case TransportKind::UsbAoaExperimental: return "USB (AOA Experimental)";
        case TransportKind::WifiLan:            return "Wi-Fi (LAN)";
        case TransportKind::Unknown:            return "Unknown";
    }
    return "Unknown";
}

struct CodecCapability {
    VideoCodec codec = VideoCodec::H264;
    CapabilityState hardware_state = CapabilityState::NotTested;
    CapabilityState software_fallback_state = CapabilityState::NotTested;
    uint32_t max_width = 0;
    uint32_t max_height = 0;
    uint32_t max_fps = 0;
    uint64_t max_bitrate_bps = 0;
    bool supports_low_latency = false;
    bool supports_10bit = false;
    std::string backend_name;
};

struct AndroidDeviceCapabilities {
    std::string manufacturer = "Unknown";
    std::string model = "Unknown";
    std::string android_version = "Unknown";
    int api_level = 0;
    Resolution physical_display{0, 0};
    std::vector<uint32_t> supported_refresh_rates;
    CapabilityState capture_state = CapabilityState::NotTested;
    Resolution max_capture_resolution{0, 0};
    std::vector<CodecCapability> encoders;
    bool supports_playback_audio = false;
};

struct WindowsDecodeCapabilities {
    std::string os_name = "Unknown";
    uint32_t os_build = 0;
    std::string cpu_brand = "Unknown";
    uint32_t cpu_cores = 0;
    uint32_t cpu_threads = 0;
    uint64_t total_ram_mb = 0;
    std::string gpu_name = "Unknown";
    std::string gpu_driver = "Unknown";
    uint64_t gpu_vram_mb = 0;
    CapabilityState probe_state = CapabilityState::NotTested;
    std::vector<CodecCapability> decoders;
};

struct WindowsRenderCapabilities {
    CapabilityState d3d11_state = CapabilityState::NotTested;
    std::string feature_level = "Unknown";
    Resolution max_monitor_resolution{0, 0};
    uint32_t max_monitor_refresh_hz = 0;
    bool supports_nv12_shader_path = false;
};

struct TransportCapabilities {
    TransportKind kind = TransportKind::Unknown;
    CapabilityState link_state = CapabilityState::NotTested;
    double measured_bandwidth_mbps = 0.0; // 0.0 means unmeasured / NOT TESTED
    double measured_rtt_ms = 0.0;
};

struct RecordingOutputCapabilities {
    bool enabled = false;
    bool passthrough_mux_supported = true;
    Resolution target_resolution{0, 0}; // 0x0 = match live stream
    uint32_t target_fps = 0;            // 0 = match live stream
    uint64_t available_disk_mb = 0;
    CapabilityState state = CapabilityState::NotTested;
};

// Complete end-to-end hardware & transport snapshot consumed by LightCam.IntelligentQualityEngine.
struct PipelineCapabilities {
    AndroidDeviceCapabilities android_device;
    WindowsDecodeCapabilities windows_decode;
    WindowsRenderCapabilities windows_render;
    TransportCapabilities transport;
    RecordingOutputCapabilities recording;
};

} // namespace lightcam::core
