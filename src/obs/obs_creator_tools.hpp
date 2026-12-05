#pragma once

#include "core/capability_state.hpp"
#include "recording/recording_types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lightcam::obs {

struct ObsWindowCaptureConfig {
    std::string window_title = "LightCam Preview";
    uint32_t canvas_width = 1920;
    uint32_t canvas_height = 1080;
    bool borderless_mode = true;
    bool preserve_aspect_ratio = true;
};

struct RecordingPreset {
    std::string name;
    recording::RecordingContainer container = recording::RecordingContainer::MKV;
    uint32_t target_width = 1920;
    uint32_t target_height = 1080;
    uint32_t target_fps = 60;
    double target_bitrate_mbps = 20.0;
    bool stream_copy_passthrough = true;
};

struct VirtualCameraStatus {
    bool supported_on_os = false; // Requires Windows 11 Build 22000+ for MFCreateVirtualCamera
    core::CapabilityState state = core::CapabilityState::NotTested;
    std::string detail;
};

// Queries whether Windows 11 Media Foundation Virtual Camera API (MFCreateVirtualCamera) is available.
// Respects OBS GPLv2: never links libobs into LightCam binaries.
VirtualCameraStatus probe_windows_virtual_camera();

// Returns built-in creator recording presets spanning 1080p, 1440p QHD, and 4K UHD.
std::vector<RecordingPreset> default_creator_recording_presets();

// Writes a real, standards-compliant 24-bit uncompressed BMP screenshot from RGB24 pixels.
bool save_screenshot_bmp(
    const std::string& file_path,
    uint32_t width,
    uint32_t height,
    const uint8_t* rgb24_pixels);

} // namespace lightcam::obs
