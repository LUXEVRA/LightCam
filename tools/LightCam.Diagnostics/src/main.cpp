#include "adb_probe.hpp"
#include "diagnostics_types.hpp"
#include "report_writer.hpp"
#include "win_gpu_d3d11_probe.hpp"
#include "win_mf_probe.hpp"
#include "win_system_probe.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

std::string current_utc_iso8601() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm = {};
#ifdef _WIN32
    gmtime_s(&utc_tm, &tt);
#else
    gmtime_r(&tt, &utc_tm);
#endif
    char buf[32] = {};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc_tm);
    return std::string(buf);
}

void print_help() {
    std::cout << "LightCam.Diagnostics v0.1.0 (Standalone Read-Only Hardware Probe)\n"
              << "Usage: lightcam_diagnostics [options]\n"
              << "  --out-dir <dir>   Directory for hardware_report.json and HARDWARE_COMPATIBILITY.md\n"
              << "  --adb <path>      Path to adb executable (default: adb in PATH)\n"
              << "  --redact          Redact Android device serial numbers in reports\n"
              << "  --help            Show this message\n";
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path out_dir = std::filesystem::current_path();
    std::string adb_path = "adb";
    bool redact = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_help();
            return 0;
        }
        if (arg == "--redact") {
            redact = true;
        } else if (arg == "--out-dir" && i + 1 < argc) {
            out_dir = argv[++i];
        } else if (arg == "--adb" && i + 1 < argc) {
            adb_path = argv[++i];
        }
    }

    using namespace lightcam::diagnostics;

    HardwareAuditReport report;
    report.generated_utc = current_utc_iso8601();
#ifdef _WIN32
    report.host_platform = "Windows x64";
#else
    report.host_platform = "Non-Windows (POSIX)";
#endif
    report.redacted = redact;

    std::cout << "[LightCam.Diagnostics] Running strictly read-only hardware audit...\n";
    report.system_info = probe_windows_system();
    report.gpus = probe_windows_gpus_and_d3d11();
    probe_media_foundation_codecs(report.gpus);
    report.adb = probe_android_devices_via_adb(adb_path);
    report.profile_matrix = build_profile_matrix(report);

    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);

    const auto json_path = out_dir / "hardware_report.json";
    const auto md_path = out_dir / "HARDWARE_COMPATIBILITY.md";

    {
        std::ofstream jf(json_path, std::ios::binary | std::ios::trunc);
        if (!jf) {
            std::cerr << "[Error] Failed to write " << json_path.string() << "\n";
            return 1;
        }
        jf << render_hardware_report_json(report);
    }

    {
        std::ofstream mf(md_path, std::ios::binary | std::ios::trunc);
        if (!mf) {
            std::cerr << "[Error] Failed to write " << md_path.string() << "\n";
            return 1;
        }
        mf << render_hardware_compatibility_markdown(report);
    }

    std::cout << "[LightCam.Diagnostics] System: " << report.system_info.os_name
              << " | CPU: " << report.system_info.cpu_brand
              << " (" << report.system_info.physical_cores << "C/" << report.system_info.logical_threads << "T)"
              << " | RAM: " << report.system_info.total_ram_mb << " MB\n";
    std::cout << "[LightCam.Diagnostics] GPUs probed: " << report.gpus.size()
              << " | Android devices detected: " << report.adb.devices.size() << "\n";
    std::cout << "[LightCam.Diagnostics] Wrote:\n"
              << "  - " << json_path.string() << "\n"
              << "  - " << md_path.string() << "\n";
    return 0;
}
