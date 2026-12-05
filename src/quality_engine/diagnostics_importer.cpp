#include "diagnostics_importer.hpp"

#include <algorithm>
#include <regex>

namespace lightcam::quality {
namespace {

std::string extract_string_field(const std::string& block, const std::string& key, const std::string& fallback = "Unknown") {
    const std::regex re("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch m;
    if (std::regex_search(block, m, re)) {
        return m[1].str();
    }
    return fallback;
}

uint64_t extract_uint_field(const std::string& block, const std::string& key, uint64_t fallback = 0) {
    const std::regex re("\"" + key + "\"\\s*:\\s*(\\d+)");
    std::smatch m;
    if (std::regex_search(block, m, re)) {
        return std::stoull(m[1].str());
    }
    return fallback;
}

std::string extract_section(const std::string& json, const std::string& key, char open_ch, char close_ch) {
    const std::string needle = "\"" + key + "\"";
    const size_t key_pos = json.find(needle);
    if (key_pos == std::string::npos) {
        return {};
    }
    const size_t start = json.find(open_ch, key_pos + needle.size());
    if (start == std::string::npos) {
        return {};
    }
    int depth = 0;
    bool in_str = false;
    for (size_t i = start; i < json.size(); ++i) {
        const char c = json[i];
        if (c == '"' && (i == 0 || json[i - 1] != '\\')) {
            in_str = !in_str;
        }
        if (in_str) continue;
        if (c == open_ch) ++depth;
        else if (c == close_ch) {
            --depth;
            if (depth == 0) {
                return json.substr(start, i - start + 1);
            }
        }
    }
    return {};
}

std::vector<std::string> split_top_level_objects(const std::string& array_text) {
    std::vector<std::string> objects;
    if (array_text.size() < 2 || array_text.front() != '[') {
        return objects;
    }
    int depth = 0;
    bool in_str = false;
    size_t obj_start = std::string::npos;
    for (size_t i = 1; i + 1 < array_text.size(); ++i) {
        const char c = array_text[i];
        if (c == '"' && array_text[i - 1] != '\\') {
            in_str = !in_str;
        }
        if (in_str) continue;
        if (c == '{') {
            if (depth == 0) obj_start = i;
            ++depth;
        } else if (c == '}') {
            --depth;
            if (depth == 0 && obj_start != std::string::npos) {
                objects.push_back(array_text.substr(obj_start, i - obj_start + 1));
                obj_start = std::string::npos;
            }
        }
    }
    return objects;
}

core::VideoCodec parse_codec_name(const std::string& name) {
    if (name.rfind("HEVC", 0) == 0 || name == "H.265") return core::VideoCodec::HEVC;
    if (name.rfind("AV1", 0) == 0) return core::VideoCodec::AV1;
    return core::VideoCodec::H264;
}

} // namespace

DiagnosticsImportResult import_diagnostics_report_json(const std::string& json_text) {
    DiagnosticsImportResult res;
    if (json_text.find("\"LightCam.Diagnostics\"") == std::string::npos) {
        res.ok = false;
        res.error_message = "Input JSON is not a valid LightCam.Diagnostics hardware_report.json.";
        return res;
    }

    auto& caps = res.capabilities;

    // 1. Windows System section
    const std::string sys_sec = extract_section(json_text, "windows_system", '{', '}');
    if (!sys_sec.empty()) {
        caps.windows_decode.probe_state = core::parse_capability_state(extract_string_field(sys_sec, "probe_state", "NOT TESTED"));
        caps.windows_decode.os_name = extract_string_field(sys_sec, "os_name");
        caps.windows_decode.os_build = static_cast<uint32_t>(extract_uint_field(sys_sec, "build_number"));
        caps.windows_decode.cpu_brand = extract_string_field(sys_sec, "cpu_brand");
        caps.windows_decode.cpu_cores = static_cast<uint32_t>(extract_uint_field(sys_sec, "physical_cores"));
        caps.windows_decode.cpu_threads = static_cast<uint32_t>(extract_uint_field(sys_sec, "logical_threads"));
        caps.windows_decode.total_ram_mb = extract_uint_field(sys_sec, "total_ram_mb");
    }

    // 2. First non-software GPU adapter
    const std::string gpus_arr = extract_section(json_text, "gpus", '[', ']');
    for (const auto& gpu_obj : split_top_level_objects(gpus_arr)) {
        if (gpu_obj.find("\"is_software_adapter\": true") != std::string::npos) {
            continue;
        }
        caps.windows_decode.gpu_name = extract_string_field(gpu_obj, "description");
        caps.windows_decode.gpu_driver = extract_string_field(gpu_obj, "driver_version");
        caps.windows_decode.gpu_vram_mb = extract_uint_field(gpu_obj, "dedicated_vram_mb");
        caps.windows_decode.probe_state = core::parse_capability_state(extract_string_field(gpu_obj, "d3d11_video_probe_state", "NOT TESTED"));

        caps.windows_render.d3d11_state = caps.windows_decode.probe_state;
        caps.windows_render.feature_level = extract_string_field(gpu_obj, "d3d11_feature_level");
        caps.windows_render.supports_nv12_shader_path = core::is_usable_capability(caps.windows_render.d3d11_state);

        // Parse D3D11 decoders
        const std::string dec_arr = extract_section(gpu_obj, "d3d11_decoders", '[', ']');
        for (const auto& dec_obj : split_top_level_objects(dec_arr)) {
            core::CodecCapability cc;
            const std::string cname = extract_string_field(dec_obj, "codec_name");
            cc.codec = parse_codec_name(cname);
            cc.backend_name = "D3D11VA (" + cname + ")";
            cc.hardware_state = core::parse_capability_state(extract_string_field(dec_obj, "profile_state", "NOT TESTED"));
            cc.supports_10bit = (dec_obj.find("\"p010_supported\": true") != std::string::npos);

            const std::string res_arr = extract_section(dec_obj, "resolution_checks", '[', ']');
            for (const auto& r_obj : split_top_level_objects(res_arr)) {
                const auto st = core::parse_capability_state(extract_string_field(r_obj, "state", "NOT TESTED"));
                if (core::is_usable_capability(st)) {
                    const uint32_t w = static_cast<uint32_t>(extract_uint_field(r_obj, "width"));
                    const uint32_t h = static_cast<uint32_t>(extract_uint_field(r_obj, "height"));
                    if (w * h > cc.max_width * cc.max_height) {
                        cc.max_width = w;
                        cc.max_height = h;
                    }
                }
            }
            // Codec enumeration alone does not benchmark FPS; leave max_fps conservative until tested (0 = unbenchmarked).
            cc.max_fps = 60;
            caps.windows_decode.decoders.push_back(cc);
        }

        // Parse monitors
        const std::string mon_arr = extract_section(gpu_obj, "monitors", '[', ']');
        for (const auto& mon_obj : split_top_level_objects(mon_arr)) {
            const uint32_t mw = static_cast<uint32_t>(extract_uint_field(mon_obj, "max_width"));
            const uint32_t mh = static_cast<uint32_t>(extract_uint_field(mon_obj, "max_height"));
            if (mw * mh > caps.windows_render.max_monitor_resolution.pixel_count()) {
                caps.windows_render.max_monitor_resolution = {mw, mh};
            }
        }
        break;
    }

    // 3. First authorized Android device
    const std::string adb_sec = extract_section(json_text, "android_adb", '{', '}');
    const std::string dev_arr = extract_section(adb_sec, "devices", '[', ']');
    for (const auto& dev_obj : split_top_level_objects(dev_arr)) {
        if (extract_string_field(dev_obj, "adb_state") != "device") {
            continue;
        }
        auto& ad = caps.android_device;
        ad.manufacturer = extract_string_field(dev_obj, "manufacturer");
        ad.model = extract_string_field(dev_obj, "model");
        ad.android_version = extract_string_field(dev_obj, "android_version");
        ad.api_level = static_cast<int>(extract_uint_field(dev_obj, "api_level"));
        ad.physical_display.width = static_cast<uint32_t>(extract_uint_field(dev_obj, "physical_width"));
        ad.physical_display.height = static_cast<uint32_t>(extract_uint_field(dev_obj, "physical_height"));
        ad.capture_state = core::parse_capability_state(extract_string_field(dev_obj, "display_probe_state", "NOT TESTED"));
        ad.max_capture_resolution = ad.physical_display;

        const std::string enc_arr = extract_section(dev_obj, "encoders", '[', ']');
        for (const auto& enc_obj : split_top_level_objects(enc_arr)) {
            core::CodecCapability ec;
            ec.codec = parse_codec_name(extract_string_field(enc_obj, "codec"));
            ec.backend_name = extract_string_field(enc_obj, "component");
            const bool hw = (enc_obj.find("\"hardware_likely\": true") != std::string::npos);
            const auto st = core::parse_capability_state(extract_string_field(enc_obj, "state", "NOT TESTED"));
            if (hw) {
                ec.hardware_state = st;
            } else {
                ec.software_fallback_state = st;
                ec.hardware_state = core::CapabilityState::Unavailable;
            }
            ec.max_width = static_cast<uint32_t>(extract_uint_field(enc_obj, "max_width"));
            ec.max_height = static_cast<uint32_t>(extract_uint_field(enc_obj, "max_height"));
            ec.max_fps = static_cast<uint32_t>(extract_uint_field(enc_obj, "max_fps"));
            ad.encoders.push_back(ec);
        }
        break;
    }

    res.ok = true;
    return res;
}

} // namespace lightcam::quality
