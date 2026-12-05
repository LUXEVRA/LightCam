#pragma once

#include "diagnostics_types.hpp"

#include <string>
#include <vector>

namespace lightcam::diagnostics {

// Pure, testable parsers for read-only ADB outputs.
std::vector<AndroidDeviceInfo> parse_adb_devices_output(const std::string& raw_output);
void parse_wm_size_output(const std::string& raw_output, AndroidDeviceInfo& device);
void parse_display_refresh_rates(const std::string& raw_output, AndroidDeviceInfo& device);
std::vector<AndroidEncoderInfo> parse_media_codec_encoders(const std::string& raw_output);

// Strictly read-only live ADB probe (never installs drivers or alters phone settings).
AdbProbeResult probe_android_devices_via_adb(const std::string& adb_executable = "adb");

} // namespace lightcam::diagnostics
