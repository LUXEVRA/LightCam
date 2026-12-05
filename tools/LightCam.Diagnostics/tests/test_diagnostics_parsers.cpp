#include "adb_probe.hpp"
#include "diagnostics_types.hpp"
#include "report_writer.hpp"

#include "test_check.hpp"
#include <fstream>
#include <iostream>
#include <string>

using namespace lightcam::diagnostics;

static void test_adb_devices_parser() {
    const std::string sample =
        "List of devices attached\n"
        "R5CT123456A            device product:m17x model:SM_M176B device:m17x transport_id:1\n"
        "XYZ987654              unauthorized transport_id:2\n"
        "OFF000111              offline transport_id:3\n";

    const auto devs = parse_adb_devices_output(sample);
    LIGHTCAM_CHECK(devs.size() == 3);
    LIGHTCAM_CHECK(devs[0].serial == "R5CT123456A");
    LIGHTCAM_CHECK(devs[0].adb_state == "device");
    LIGHTCAM_CHECK(devs[0].model == "SM_M176B");
    LIGHTCAM_CHECK(devs[1].adb_state == "unauthorized");
    LIGHTCAM_CHECK(devs[2].adb_state == "offline");
}

static void test_display_and_codec_parsers() {
    AndroidDeviceInfo dev;
    parse_wm_size_output("Physical size: 1080x2340\nOverride size: 1080x2340\n", dev);
    LIGHTCAM_CHECK(dev.physical_width == 1080);
    LIGHTCAM_CHECK(dev.physical_height == 2340);
    LIGHTCAM_CHECK(dev.display_probe_state == CapabilityState::Detected);

    parse_display_refresh_rates(
        "supportedModes=[DisplayModeRecord{id=1, width=1080, height=2340, fps=60.0}, "
        "DisplayModeRecord{id=2, width=1080, height=2340, fps=90.0}]",
        dev
    );
    LIGHTCAM_CHECK(dev.refresh_rates_hz.size() == 2);
    LIGHTCAM_CHECK(dev.refresh_rates_hz[0] == 60.0);
    LIGHTCAM_CHECK(dev.refresh_rates_hz[1] == 90.0);

    const std::string codec_dump =
        "MediaCodec: c2.exynos.h264.encoder\n"
        "  type: video/avc\n"
        "  max-size: 3840x2160\n"
        "  frame-rate: 1-60\n"
        "  bitrate: 1-60000000\n"
        "MediaCodec: c2.exynos.hevc.encoder\n"
        "  type: video/hevc\n"
        "  max-size: 3840x2160\n"
        "  frame-rate: 1-30\n"
        "MediaCodec: c2.android.avc.encoder\n"
        "  type: video/avc\n"
        "  max-size: 1920x1080\n";

    const auto encs = parse_media_codec_encoders(codec_dump);
    LIGHTCAM_CHECK(encs.size() == 3);
    LIGHTCAM_CHECK(encs[0].codec_label == "H.264");
    LIGHTCAM_CHECK(encs[0].is_hardware_likely == true);
    LIGHTCAM_CHECK(encs[0].max_width == 3840 && encs[0].max_height == 2160);
    LIGHTCAM_CHECK(encs[0].max_fps == 60);
    LIGHTCAM_CHECK(encs[1].codec_label == "HEVC");
    LIGHTCAM_CHECK(encs[1].is_hardware_likely == true);
    LIGHTCAM_CHECK(encs[1].max_fps == 30);
    LIGHTCAM_CHECK(encs[2].is_hardware_likely == false);
}

static void test_profile_matrix_and_reports() {
    HardwareAuditReport report;
    report.generated_utc = "2026-12-06T00:00:00Z";
    report.host_platform = "Windows x64 (Unit Test Fixture)";
    report.redacted = true;

    GpuAdapterInfo gpu;
    gpu.adapter_index = 0;
    gpu.description = "Fixture Legacy GPU";
    gpu.dedicated_vram_mb = 2048;
    gpu.d3d11_video_probe_state = CapabilityState::Verified;

    D3D11CodecDecodeInfo h264;
    h264.codec_name = "H.264";
    h264.profile_state = CapabilityState::Verified;
    h264.nv12_format_supported = true;
    h264.resolution_checks = {
        {"1080p", 1920, 1080, CapabilityState::Verified, 2, "ok"},
        {"1440p", 2560, 1440, CapabilityState::Verified, 2, "ok"},
        {"2160p", 3840, 2160, CapabilityState::Unavailable, 0, "none"}
    };

    D3D11CodecDecodeInfo hevc;
    hevc.codec_name = "HEVC_MAIN";
    hevc.profile_state = CapabilityState::Unavailable;
    hevc.resolution_checks = {
        {"1080p", 1920, 1080, CapabilityState::Unavailable, 0, "none"},
        {"1440p", 2560, 1440, CapabilityState::Unavailable, 0, "none"},
        {"2160p", 3840, 2160, CapabilityState::Unavailable, 0, "none"}
    };

    gpu.d3d11_decoders = {h264, hevc};
    report.gpus.push_back(gpu);

    AndroidDeviceInfo phone;
    phone.serial = "R5CT123456A";
    phone.adb_state = "device";
    phone.physical_width = 1080;
    phone.physical_height = 2340;
    phone.display_probe_state = CapabilityState::Detected;
    report.adb.adb_found = true;
    report.adb.devices.push_back(phone);

    report.profile_matrix = build_profile_matrix(report);
    LIGHTCAM_CHECK(report.profile_matrix.size() == 6);
    LIGHTCAM_CHECK(report.profile_matrix[0].windows_h264_hw == CapabilityState::Verified);
    LIGHTCAM_CHECK(report.profile_matrix[0].windows_hevc_hw == CapabilityState::Unavailable);
    LIGHTCAM_CHECK(report.profile_matrix[0].resolution_relation == "Downscaled");
    LIGHTCAM_CHECK(report.profile_matrix[4].resolution_relation == "Upscaled (Non-Native Detail)");
    LIGHTCAM_CHECK(report.profile_matrix[4].windows_h264_hw == CapabilityState::Unavailable);

    const std::string json = render_hardware_report_json(report);
    LIGHTCAM_CHECK(json.find("\"P6_2160P60\"") != std::string::npos);
    LIGHTCAM_CHECK(json.find("[REDACTED_456A]") != std::string::npos);
    LIGHTCAM_CHECK(json.find("R5CT123456A") == std::string::npos);

    const std::string md = render_hardware_compatibility_markdown(report);
    LIGHTCAM_CHECK(md.find("QHD / Consumer 2K") != std::string::npos);
    LIGHTCAM_CHECK(md.find("Upscaled (Non-Native Detail)") != std::string::npos);

    // Emit sample fixture JSON for automated json.tool schema validation
    std::ofstream f("test_fixture_report.json");
    f << json;
}

int main() {
    test_adb_devices_parser();
    test_display_and_codec_parsers();
    test_profile_matrix_and_reports();
    std::cout << "[PASS] All LightCam.Diagnostics C++20 unit tests passed.\n";
    return 0;
}
