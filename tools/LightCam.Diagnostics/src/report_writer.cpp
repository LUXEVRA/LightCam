#include "report_writer.hpp"

#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <iterator>
#include <sstream>

namespace lightcam::diagnostics {
namespace {

std::string json_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char c : input) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string redact_serial(const std::string& serial, bool redact) {
    if (!redact || serial.size() <= 4) {
        return redact ? "[REDACTED]" : serial;
    }
    return "[REDACTED_" + serial.substr(serial.size() - 4) + "]";
}

CapabilityState lookup_gpu_codec_at_res(
    const std::vector<GpuAdapterInfo>& gpus,
    const std::string& codec_prefix,
    uint32_t width,
    uint32_t height) {

    if (gpus.empty()) {
        return CapabilityState::NotTested;
    }
    CapabilityState best = CapabilityState::Unavailable;
    bool any_probed = false;

    for (const auto& gpu : gpus) {
        if (gpu.is_software_adapter) {
            continue;
        }
        if (gpu.d3d11_video_probe_state == CapabilityState::NotTested) {
            continue;
        }
        any_probed = true;
        for (const auto& dec : gpu.d3d11_decoders) {
            if (dec.codec_name.rfind(codec_prefix, 0) != 0) {
                continue;
            }
            for (const auto& chk : dec.resolution_checks) {
                if (chk.width == width && chk.height == height) {
                    if (chk.state == CapabilityState::Verified) {
                        return CapabilityState::Verified;
                    }
                    if (chk.state == CapabilityState::Detected && best == CapabilityState::Unavailable) {
                        best = CapabilityState::Detected;
                    }
                }
            }
        }
    }
    return any_probed ? best : CapabilityState::NotTested;
}

CapabilityState lookup_android_encode_support(
    const AdbProbeResult& adb,
    uint32_t width,
    uint32_t height,
    uint32_t fps) {

    for (const auto& dev : adb.devices) {
        if (dev.adb_state != "device") {
            continue;
        }
        if (dev.encoders.empty()) {
            return CapabilityState::NotTested;
        }
        bool any_dim_known = false;
        for (const auto& enc : dev.encoders) {
            if (!enc.is_hardware_likely) {
                continue;
            }
            if (enc.max_width > 0 && enc.max_height > 0) {
                any_dim_known = true;
                const bool dim_ok = (enc.max_width >= width && enc.max_height >= height) ||
                                    (enc.max_width >= height && enc.max_height >= width);
                const bool fps_ok = (enc.max_fps == 0 || enc.max_fps >= fps);
                if (dim_ok && fps_ok) {
                    return CapabilityState::Detected;
                }
            }
        }
        return any_dim_known ? CapabilityState::Unavailable : CapabilityState::NotTested;
    }
    return CapabilityState::NotTested;
}

std::string classify_resolution_relation(const AdbProbeResult& adb, uint32_t width, uint32_t height) {
    for (const auto& dev : adb.devices) {
        if (dev.adb_state != "device" || dev.physical_width == 0 || dev.physical_height == 0) {
            continue;
        }
        const uint32_t phys_long = std::max(dev.physical_width, dev.physical_height);
        const uint32_t phys_short = std::min(dev.physical_width, dev.physical_height);
        const uint32_t req_long = std::max(width, height);
        const uint32_t req_short = std::min(width, height);

        if (req_long == phys_long && req_short == phys_short) {
            return "Native";
        }
        if (req_long <= phys_long && req_short <= phys_short) {
            return "Downscaled";
        }
        return "Upscaled (Non-Native Detail)";
    }
    return "NOT TESTED";
}

} // namespace

std::vector<ProfileAssessment> build_profile_matrix(const HardwareAuditReport& report) {
    struct TargetSpec {
        const char* id;
        const char* label;
        uint32_t w;
        uint32_t h;
        uint32_t fps;
    };

    const TargetSpec specs[] = {
        {"P1_1080P30", "1920 x 1080 @ 30 FPS (Full HD)",          1920, 1080, 30},
        {"P2_1080P60", "1920 x 1080 @ 60 FPS (Full HD)",          1920, 1080, 60},
        {"P3_1440P30", "2560 x 1440 @ 30 FPS (QHD / Consumer 2K)",2560, 1440, 30},
        {"P4_1440P60", "2560 x 1440 @ 60 FPS (QHD / Consumer 2K)",2560, 1440, 60},
        {"P5_2160P30", "3840 x 2160 @ 30 FPS (4K UHD)",           3840, 2160, 30},
        {"P6_2160P60", "3840 x 2160 @ 60 FPS (4K UHD)",           3840, 2160, 60}
    };

    std::vector<ProfileAssessment> matrix;
    matrix.reserve(std::size(specs));

    for (const auto& s : specs) {
        ProfileAssessment p;
        p.profile_id = s.id;
        p.label = s.label;
        p.width = s.w;
        p.height = s.h;
        p.fps = s.fps;
        p.windows_h264_hw = lookup_gpu_codec_at_res(report.gpus, "H.264", s.w, s.h);
        p.windows_hevc_hw = lookup_gpu_codec_at_res(report.gpus, "HEVC", s.w, s.h);
        p.windows_av1_hw = lookup_gpu_codec_at_res(report.gpus, "AV1", s.w, s.h);
        p.android_encode = lookup_android_encode_support(report.adb, s.w, s.h, s.fps);
        p.resolution_relation = classify_resolution_relation(report.adb, s.w, s.h);
        p.notes = "Live throughput and FPS delivery remain NOT TESTED until Milestone 5 benchmarking.";
        matrix.push_back(std::move(p));
    }
    return matrix;
}

std::string render_hardware_report_json(const HardwareAuditReport& report) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"tool\": \"LightCam.Diagnostics\",\n";
    o << "  \"tool_version\": \"" << json_escape(report.tool_version) << "\",\n";
    o << "  \"generated_utc\": \"" << json_escape(report.generated_utc) << "\",\n";
    o << "  \"host_platform\": \"" << json_escape(report.host_platform) << "\",\n";
    o << "  \"redacted\": " << (report.redacted ? "true" : "false") << ",\n";

    // System info
    o << "  \"windows_system\": {\n";
    o << "    \"probe_state\": \"" << to_string(report.system_info.probe_state) << "\",\n";
    o << "    \"os_name\": \"" << json_escape(report.system_info.os_name) << "\",\n";
    o << "    \"major_version\": " << report.system_info.major_version << ",\n";
    o << "    \"minor_version\": " << report.system_info.minor_version << ",\n";
    o << "    \"build_number\": " << report.system_info.build_number << ",\n";
    o << "    \"architecture\": \"" << json_escape(report.system_info.architecture) << "\",\n";
    o << "    \"cpu_brand\": \"" << json_escape(report.system_info.cpu_brand) << "\",\n";
    o << "    \"physical_cores\": " << report.system_info.physical_cores << ",\n";
    o << "    \"logical_threads\": " << report.system_info.logical_threads << ",\n";
    o << "    \"total_ram_mb\": " << report.system_info.total_ram_mb << ",\n";
    o << "    \"available_ram_mb\": " << report.system_info.available_ram_mb << ",\n";
    o << "    \"note\": \"" << json_escape(report.system_info.note) << "\"\n";
    o << "  },\n";

    // GPUs
    o << "  \"gpus\": [\n";
    for (size_t i = 0; i < report.gpus.size(); ++i) {
        const auto& g = report.gpus[i];
        o << "    {\n";
        o << "      \"adapter_index\": " << g.adapter_index << ",\n";
        o << "      \"description\": \"" << json_escape(g.description) << "\",\n";
        o << "      \"vendor_id\": " << g.vendor_id << ",\n";
        o << "      \"device_id\": " << g.device_id << ",\n";
        o << "      \"dedicated_vram_mb\": " << g.dedicated_vram_mb << ",\n";
        o << "      \"shared_system_mem_mb\": " << g.shared_system_mem_mb << ",\n";
        o << "      \"driver_version\": \"" << json_escape(g.driver_version) << "\",\n";
        o << "      \"d3d11_feature_level\": \"" << json_escape(g.d3d11_feature_level) << "\",\n";
        o << "      \"is_software_adapter\": " << (g.is_software_adapter ? "true" : "false") << ",\n";
        o << "      \"d3d11_video_probe_state\": \"" << to_string(g.d3d11_video_probe_state) << "\",\n";
        o << "      \"total_d3d11_decoder_profiles\": " << g.total_d3d11_decoder_profiles << ",\n";

        o << "      \"d3d11_decoders\": [\n";
        for (size_t d = 0; d < g.d3d11_decoders.size(); ++d) {
            const auto& dec = g.d3d11_decoders[d];
            o << "        {\n";
            o << "          \"codec_name\": \"" << json_escape(dec.codec_name) << "\",\n";
            o << "          \"profile_state\": \"" << to_string(dec.profile_state) << "\",\n";
            o << "          \"nv12_supported\": " << (dec.nv12_format_supported ? "true" : "false") << ",\n";
            o << "          \"p010_supported\": " << (dec.p010_format_supported ? "true" : "false") << ",\n";
            o << "          \"resolution_checks\": [\n";
            for (size_t r = 0; r < dec.resolution_checks.size(); ++r) {
                const auto& chk = dec.resolution_checks[r];
                o << "            {\"label\": \"" << json_escape(chk.profile_label)
                  << "\", \"width\": " << chk.width << ", \"height\": " << chk.height
                  << ", \"state\": \"" << to_string(chk.state)
                  << "\", \"config_count\": " << chk.decoder_config_count << "}"
                  << (r + 1 < dec.resolution_checks.size() ? "," : "") << "\n";
            }
            o << "          ],\n";
            o << "          \"detail\": \"" << json_escape(dec.detail) << "\"\n";
            o << "        }" << (d + 1 < g.d3d11_decoders.size() ? "," : "") << "\n";
        }
        o << "      ],\n";

        o << "      \"media_foundation_hw_codecs\": [\n";
        for (size_t m = 0; m < g.mf_hardware_codecs.size(); ++m) {
            const auto& mf = g.mf_hardware_codecs[m];
            o << "        {\"codec\": \"" << json_escape(mf.codec_name)
              << "\", \"direction\": \"" << json_escape(mf.direction)
              << "\", \"state\": \"" << to_string(mf.state)
              << "\", \"mft_count\": " << mf.hardware_mft_count
              << ", \"detail\": \"" << json_escape(mf.detail) << "\"}"
              << (m + 1 < g.mf_hardware_codecs.size() ? "," : "") << "\n";
        }
        o << "      ],\n";

        o << "      \"monitors\": [\n";
        for (size_t mon_i = 0; mon_i < g.monitors.size(); ++mon_i) {
            const auto& mon = g.monitors[mon_i];
            o << "        {\"output\": \"" << json_escape(mon.output_name)
              << "\", \"max_width\": " << mon.max_width
              << ", \"max_height\": " << mon.max_height
              << ", \"max_refresh_hz\": " << std::fixed << std::setprecision(2) << mon.max_refresh_hz << "}"
              << (mon_i + 1 < g.monitors.size() ? "," : "") << "\n";
        }
        o << "      ]\n";
        o << "    }" << (i + 1 < report.gpus.size() ? "," : "") << "\n";
    }
    o << "  ],\n";

    // ADB / Android
    o << "  \"android_adb\": {\n";
    o << "    \"adb_found\": " << (report.adb.adb_found ? "true" : "false") << ",\n";
    o << "    \"adb_version\": \"" << json_escape(report.adb.adb_version) << "\",\n";
    o << "    \"probe_state\": \"" << to_string(report.adb.probe_state) << "\",\n";
    o << "    \"error_message\": \"" << json_escape(report.adb.error_message) << "\",\n";
    o << "    \"devices\": [\n";
    for (size_t i = 0; i < report.adb.devices.size(); ++i) {
        const auto& dev = report.adb.devices[i];
        o << "      {\n";
        o << "        \"serial\": \"" << json_escape(redact_serial(dev.serial, report.redacted)) << "\",\n";
        o << "        \"adb_state\": \"" << json_escape(dev.adb_state) << "\",\n";
        o << "        \"manufacturer\": \"" << json_escape(dev.manufacturer) << "\",\n";
        o << "        \"model\": \"" << json_escape(dev.model) << "\",\n";
        o << "        \"android_version\": \"" << json_escape(dev.android_version) << "\",\n";
        o << "        \"api_level\": " << dev.api_level << ",\n";
        o << "        \"physical_width\": " << dev.physical_width << ",\n";
        o << "        \"physical_height\": " << dev.physical_height << ",\n";
        o << "        \"display_probe_state\": \"" << to_string(dev.display_probe_state) << "\",\n";
        o << "        \"codec_probe_state\": \"" << to_string(dev.codec_probe_state) << "\",\n";
        o << "        \"refresh_rates_hz\": [";
        for (size_t r = 0; r < dev.refresh_rates_hz.size(); ++r) {
            o << std::fixed << std::setprecision(1) << dev.refresh_rates_hz[r]
              << (r + 1 < dev.refresh_rates_hz.size() ? ", " : "");
        }
        o << "],\n";
        o << "        \"encoders\": [\n";
        for (size_t e = 0; e < dev.encoders.size(); ++e) {
            const auto& enc = dev.encoders[e];
            o << "          {\"codec\": \"" << json_escape(enc.codec_label)
              << "\", \"mime\": \"" << json_escape(enc.mime_type)
              << "\", \"component\": \"" << json_escape(enc.component_name)
              << "\", \"hardware_likely\": " << (enc.is_hardware_likely ? "true" : "false")
              << ", \"state\": \"" << to_string(enc.state)
              << "\", \"max_width\": " << enc.max_width
              << ", \"max_height\": " << enc.max_height
              << ", \"max_fps\": " << enc.max_fps << "}"
              << (e + 1 < dev.encoders.size() ? "," : "") << "\n";
        }
        o << "        ]\n";
        o << "      }" << (i + 1 < report.adb.devices.size() ? "," : "") << "\n";
    }
    o << "    ]\n";
    o << "  },\n";

    // 6-profile assessment matrix
    o << "  \"profile_matrix\": [\n";
    for (size_t i = 0; i < report.profile_matrix.size(); ++i) {
        const auto& p = report.profile_matrix[i];
        o << "    {\"profile_id\": \"" << json_escape(p.profile_id)
          << "\", \"width\": " << p.width
          << ", \"height\": " << p.height
          << ", \"fps\": " << p.fps
          << ", \"windows_h264_hw\": \"" << to_string(p.windows_h264_hw)
          << "\", \"windows_hevc_hw\": \"" << to_string(p.windows_hevc_hw)
          << "\", \"windows_av1_hw\": \"" << to_string(p.windows_av1_hw)
          << "\", \"android_encode\": \"" << to_string(p.android_encode)
          << "\", \"resolution_relation\": \"" << json_escape(p.resolution_relation) << "\"}"
          << (i + 1 < report.profile_matrix.size() ? "," : "") << "\n";
    }
    o << "  ]\n";
    o << "}\n";
    return o.str();
}

std::string render_hardware_compatibility_markdown(const HardwareAuditReport& report) {
    std::ostringstream md;
    md << "# LightCam Hardware Compatibility Report (Generated by LightCam.Diagnostics)\n\n";
    md << "**Generated (UTC):** " << report.generated_utc << "  \n";
    md << "**Tool Version:** " << report.tool_version << "  \n";
    md << "**Host Platform:** " << report.host_platform << "\n\n";
    md << "Status Legend: `DETECTED` (reported by OS/API) | `VERIFIED` (validated via decoder config check) | `UNAVAILABLE` (confirmed unsupported) | `NOT TESTED` (not probed in this run).\n\n";

    md << "## 1. Windows Host System\n\n";
    md << "| Component | Value | Status |\n";
    md << "|---|---|---|\n";
    md << "| Operating System | " << report.system_info.os_name << " (Build " << report.system_info.build_number << ", " << report.system_info.architecture << ") | " << to_string(report.system_info.probe_state) << " |\n";
    md << "| CPU | " << report.system_info.cpu_brand << " (" << report.system_info.physical_cores << "C / " << report.system_info.logical_threads << "T) | " << to_string(report.system_info.probe_state) << " |\n";
    md << "| RAM | " << report.system_info.total_ram_mb << " MB total (" << report.system_info.available_ram_mb << " MB available) | " << to_string(report.system_info.probe_state) << " |\n\n";

    md << "## 2. GPU, D3D11 Hardware Decode & Media Foundation Codecs\n\n";
    if (report.gpus.empty()) {
        md << "No Windows GPU adapters were probed (`NOT TESTED`).\n\n";
    } else {
        for (const auto& g : report.gpus) {
            md << "### Adapter " << g.adapter_index << ": " << g.description << "\n\n";
            md << "- **Driver Version:** " << g.driver_version << " | **VRAM:** " << g.dedicated_vram_mb << " MB | **D3D11 Feature Level:** " << g.d3d11_feature_level << " | **Probe Status:** " << to_string(g.d3d11_video_probe_state) << "\n\n";
            md << "| D3D11 Codec Profile | Status | NV12 | P010 | 1080p / 1440p / 2160p Config Check |\n";
            md << "|---|---|---|---|---|\n";
            for (const auto& d : g.d3d11_decoders) {
                std::ostringstream res_summary;
                for (size_t r = 0; r < d.resolution_checks.size(); ++r) {
                    res_summary << d.resolution_checks[r].profile_label << ": " << to_string(d.resolution_checks[r].state);
                    if (r + 1 < d.resolution_checks.size()) res_summary << ", ";
                }
                md << "| " << d.codec_name << " | " << to_string(d.profile_state)
                   << " | " << (d.nv12_format_supported ? "Yes" : "No")
                   << " | " << (d.p010_format_supported ? "Yes" : "No")
                   << " | " << res_summary.str() << " |\n";
            }
            md << "\n";
        }
    }

    md << "## 3. Connected Android Devices (ADB Read-Only Probe)\n\n";
    if (!report.adb.adb_found) {
        md << "ADB not found (`NOT TESTED`): " << report.adb.error_message << "\n\n";
    } else if (report.adb.devices.empty()) {
        md << "ADB detected (" << report.adb.adb_version << "), but no Android devices are currently connected (`NOT TESTED`).\n\n";
    } else {
        for (const auto& dev : report.adb.devices) {
            md << "### " << dev.manufacturer << " " << dev.model << " (`" << redact_serial(dev.serial, report.redacted) << "`)\n\n";
            md << "- **ADB State:** " << dev.adb_state << " | **Android:** " << dev.android_version << " (API " << dev.api_level << ")\n";
            md << "- **Physical Display:** " << dev.physical_width << " x " << dev.physical_height << " (" << to_string(dev.display_probe_state) << ")\n";
            md << "- **Detected Encoders:** " << dev.encoders.size() << " (" << to_string(dev.codec_probe_state) << ")\n\n";
        }
    }

    md << "## 4. Six-Profile Capability Assessment Matrix\n\n";
    md << "| Profile | Win H.264 HW | Win HEVC HW | Win AV1 HW | Android HW Encode | Source Relation |\n";
    md << "|---|---|---|---|---|---|\n";
    for (const auto& p : report.profile_matrix) {
        md << "| " << p.label
           << " | " << to_string(p.windows_h264_hw)
           << " | " << to_string(p.windows_hevc_hw)
           << " | " << to_string(p.windows_av1_hw)
           << " | " << to_string(p.android_encode)
           << " | " << p.resolution_relation << " |\n";
    }
    md << "\n*Note: Passing static hardware capability checks does not guarantee sustained real-time FPS; live throughput and latency remain `NOT TESTED` until benchmarked.*\n";
    return md.str();
}

} // namespace lightcam::diagnostics
