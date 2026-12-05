#include "adb_probe.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <regex>
#include <set>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif

namespace lightcam::diagnostics {
namespace {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string to_lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool is_safe_serial(const std::string& serial) {
    if (serial.empty() || serial.size() > 128) {
        return false;
    }
    for (char c : serial) {
        const bool ok = std::isalnum(static_cast<unsigned char>(c)) ||
                        c == '.' || c == ':' || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool is_software_codec_name(const std::string& name) {
    const std::string low = to_lower(name);
    return low.find("c2.android.") != std::string::npos ||
           low.find("omx.google.") != std::string::npos ||
           low.find(".sw.") != std::string::npos ||
           low.find("ffmpeg") != std::string::npos;
}

struct CommandOutput {
    bool launched = false;
    int exit_code = -1;
    std::string stdout_text;
};

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 1) {
        return {};
    }
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

std::wstring quote_win_arg(const std::wstring& arg) {
    if (arg.find_first_of(L" \t\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring quoted = L"\"";
    for (wchar_t ch : arg) {
        if (ch == L'"') {
            quoted += L"\\\"";
        } else {
            quoted += ch;
        }
    }
    quoted += L"\"";
    return quoted;
}

CommandOutput run_process_readonly(const std::string& exe, const std::vector<std::string>& args) {
    CommandOutput res;

    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE read_pipe = nullptr;
    HANDLE write_pipe = nullptr;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) {
        return res;
    }
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = write_pipe;
    si.hStdError = write_pipe;

    PROCESS_INFORMATION pi = {};

    std::wstring cmdline = quote_win_arg(utf8_to_wide(exe));
    for (const auto& a : args) {
        cmdline += L" ";
        cmdline += quote_win_arg(utf8_to_wide(a));
    }

    std::vector<wchar_t> cmd_buf(cmdline.begin(), cmdline.end());
    cmd_buf.push_back(L'\0');

    const BOOL ok = CreateProcessW(
        nullptr,
        cmd_buf.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi
    );

    CloseHandle(write_pipe);

    if (!ok) {
        CloseHandle(read_pipe);
        return res;
    }

    res.launched = true;
    char buf[4096];
    DWORD bytes_read = 0;
    // Cap capture to 2 MB to stay strictly lightweight on 8 GB RAM systems.
    constexpr size_t kMaxOutputBytes = 2U * 1024U * 1024U;
    while (ReadFile(read_pipe, buf, sizeof(buf), &bytes_read, nullptr) && bytes_read > 0) {
        if (res.stdout_text.size() < kMaxOutputBytes) {
            res.stdout_text.append(buf, bytes_read);
        }
    }

    WaitForSingleObject(pi.hProcess, 10000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    res.exit_code = static_cast<int>(exit_code);

    CloseHandle(read_pipe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return res;
}
#else
CommandOutput run_process_readonly(const std::string& exe, const std::vector<std::string>& args) {
    CommandOutput res;
    std::ostringstream cmd;
    cmd << "'" << exe << "'";
    for (const auto& a : args) {
        cmd << " '" << a << "'";
    }
    cmd << " 2>&1";
    FILE* pipe = popen(cmd.str().c_str(), "r");
    if (!pipe) {
        return res;
    }
    res.launched = true;
    char buf[4096];
    constexpr size_t kMaxOutputBytes = 2U * 1024U * 1024U;
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        if (res.stdout_text.size() < kMaxOutputBytes) {
            res.stdout_text += buf;
        }
    }
    res.exit_code = pclose(pipe);
    return res;
}
#endif

} // namespace

std::vector<AndroidDeviceInfo> parse_adb_devices_output(const std::string& raw_output) {
    std::vector<AndroidDeviceInfo> devices;
    std::istringstream iss(raw_output);
    std::string line;

    while (std::getline(iss, line)) {
        line = trim(line);
        if (line.empty() || line.rfind("List of devices", 0) == 0 || line[0] == '*') {
            continue;
        }
        std::istringstream ls(line);
        std::string serial;
        std::string state;
        if (!(ls >> serial >> state)) {
            continue;
        }

        AndroidDeviceInfo dev;
        dev.serial = serial;
        dev.adb_state = state;

        std::string token;
        while (ls >> token) {
            if (token.rfind("model:", 0) == 0) {
                dev.model = token.substr(6);
            }
        }
        if (state == "unauthorized") {
            dev.note = "Device is unauthorized. Approve the RSA USB debugging prompt on the phone.";
        } else if (state == "offline") {
            dev.note = "Device is offline. Reconnect USB cable or verify USB mode.";
        }
        devices.push_back(std::move(dev));
    }
    return devices;
}

void parse_wm_size_output(const std::string& raw_output, AndroidDeviceInfo& device) {
    static const std::regex phys_re(R"(Physical size:\s*(\d+)x(\d+))", std::regex::icase);
    static const std::regex over_re(R"(Override size:\s*(\d+)x(\d+))", std::regex::icase);

    std::smatch m;
    if (std::regex_search(raw_output, m, phys_re)) {
        device.physical_width = static_cast<uint32_t>(std::stoul(m[1].str()));
        device.physical_height = static_cast<uint32_t>(std::stoul(m[2].str()));
        device.display_probe_state = CapabilityState::Detected;
    }
    if (std::regex_search(raw_output, m, over_re)) {
        device.override_width = static_cast<uint32_t>(std::stoul(m[1].str()));
        device.override_height = static_cast<uint32_t>(std::stoul(m[2].str()));
    }
}

void parse_display_refresh_rates(const std::string& raw_output, AndroidDeviceInfo& device) {
    static const std::regex fps_re(R"((?:fps|refreshRate)=([0-9]+(?:\.[0-9]+)?))", std::regex::icase);
    std::set<int> rounded_seen;
    std::vector<double> rates;

    auto begin = std::sregex_iterator(raw_output.begin(), raw_output.end(), fps_re);
    auto end = std::sregex_iterator();
    for (auto it = begin; it != end; ++it) {
        const double hz = std::stod((*it)[1].str());
        if (hz >= 24.0 && hz <= 240.0) {
            const int rounded = static_cast<int>(std::lround(hz));
            if (rounded_seen.insert(rounded).second) {
                rates.push_back(hz);
            }
        }
    }
    std::sort(rates.begin(), rates.end());
    device.refresh_rates_hz = std::move(rates);
    if (!device.refresh_rates_hz.empty() && device.display_probe_state == CapabilityState::NotTested) {
        device.display_probe_state = CapabilityState::Detected;
    }
}

std::vector<AndroidEncoderInfo> parse_media_codec_encoders(const std::string& raw_output) {
    std::vector<AndroidEncoderInfo> encoders;
    std::istringstream iss(raw_output);
    std::string line;

    // Matches common Android dumpsys media.codec / media_codecs lines across Android 10-15.
    static const std::regex comp_re(R"((?:MediaCodec|name|component)[:=\s\"]+([A-Za-z0-9_.-]+(?:enc|encoder)[A-Za-z0-9_.-]*))", std::regex::icase);
    static const std::regex max_size_re(R"((\d{3,4})x(\d{3,4}))");
    static const std::regex fps_range_re(R"((?:frame-rate|fps)[^\d]*(\d+)\s*[-–]\s*(\d+))", std::regex::icase);
    static const std::regex bitrate_re(R"(bitrate[^\d]*(\d+)\s*[-–]\s*(\d+))", std::regex::icase);

    AndroidEncoderInfo current;
    bool in_encoder = false;

    auto flush_current = [&]() {
        if (!in_encoder || current.component_name.empty()) {
            return;
        }
        if (current.mime_type.empty()) {
            const std::string low = to_lower(current.component_name);
            if (low.find("avc") != std::string::npos || low.find("h264") != std::string::npos) {
                current.mime_type = "video/avc";
                current.codec_label = "H.264";
            } else if (low.find("hevc") != std::string::npos || low.find("h265") != std::string::npos) {
                current.mime_type = "video/hevc";
                current.codec_label = "HEVC";
            } else if (low.find("av1") != std::string::npos || low.find("av01") != std::string::npos) {
                current.mime_type = "video/av01";
                current.codec_label = "AV1";
            }
        }
        if (!current.mime_type.empty()) {
            current.is_hardware_likely = !is_software_codec_name(current.component_name);
            current.state = CapabilityState::Detected;
            encoders.push_back(current);
        }
        current = AndroidEncoderInfo{};
        in_encoder = false;
    };

    while (std::getline(iss, line)) {
        const std::string trimmed = trim(line);
        if (trimmed.empty()) {
            continue;
        }
        const std::string low = to_lower(trimmed);

        std::smatch m;
        if (std::regex_search(trimmed, m, comp_re)) {
            flush_current();
            current.component_name = m[1].str();
            current.raw_detail = trimmed;
            in_encoder = true;
        }

        if (!in_encoder) {
            continue;
        }

        if (low.find("video/avc") != std::string::npos) {
            current.mime_type = "video/avc";
            current.codec_label = "H.264";
        } else if (low.find("video/hevc") != std::string::npos) {
            current.mime_type = "video/hevc";
            current.codec_label = "HEVC";
        } else if (low.find("video/av01") != std::string::npos) {
            current.mime_type = "video/av01";
            current.codec_label = "AV1";
        }

        if (low.find("size") != std::string::npos || low.find("max") != std::string::npos) {
            auto it = std::sregex_iterator(trimmed.begin(), trimmed.end(), max_size_re);
            auto end = std::sregex_iterator();
            for (; it != end; ++it) {
                const uint32_t w = static_cast<uint32_t>(std::stoul((*it)[1].str()));
                const uint32_t h = static_cast<uint32_t>(std::stoul((*it)[2].str()));
                if (w * h > current.max_width * current.max_height) {
                    current.max_width = w;
                    current.max_height = h;
                }
            }
        }

        if (std::regex_search(trimmed, m, fps_range_re)) {
            const uint32_t hi = static_cast<uint32_t>(std::stoul(m[2].str()));
            if (hi > current.max_fps) {
                current.max_fps = hi;
            }
        }

        if (std::regex_search(trimmed, m, bitrate_re)) {
            const uint64_t hi = std::stoull(m[2].str());
            if (hi > current.max_bitrate_bps) {
                current.max_bitrate_bps = hi;
            }
        }
    }
    flush_current();

    return encoders;
}

AdbProbeResult probe_android_devices_via_adb(const std::string& adb_executable) {
    AdbProbeResult result;
    result.adb_path = adb_executable;

    const auto ver = run_process_readonly(adb_executable, {"version"});
    if (!ver.launched || ver.exit_code != 0) {
        result.adb_found = false;
        result.probe_state = CapabilityState::NotTested;
        result.error_message = "ADB executable not found or failed to launch (" + adb_executable + ").";
        return result;
    }

    result.adb_found = true;
    {
        std::istringstream iss(ver.stdout_text);
        std::getline(iss, result.adb_version);
        result.adb_version = trim(result.adb_version);
    }

    const auto devs_out = run_process_readonly(adb_executable, {"devices", "-l"});
    if (!devs_out.launched || devs_out.exit_code != 0) {
        result.probe_state = CapabilityState::NotTested;
        result.error_message = "Failed to execute 'adb devices -l'.";
        return result;
    }

    result.devices = parse_adb_devices_output(devs_out.stdout_text);
    result.probe_state = CapabilityState::Detected;

    for (auto& dev : result.devices) {
        if (dev.adb_state != "device" || !is_safe_serial(dev.serial)) {
            continue;
        }

        auto run_shell = [&](const std::vector<std::string>& shell_args) -> std::string {
            std::vector<std::string> full = {"-s", dev.serial, "shell"};
            full.insert(full.end(), shell_args.begin(), shell_args.end());
            const auto out = run_process_readonly(adb_executable, full);
            return (out.launched && out.exit_code == 0) ? trim(out.stdout_text) : std::string{};
        };

        const std::string mfg = run_shell({"getprop", "ro.product.manufacturer"});
        if (!mfg.empty()) dev.manufacturer = mfg;

        const std::string mdl = run_shell({"getprop", "ro.product.model"});
        if (!mdl.empty()) dev.model = mdl;

        const std::string rel = run_shell({"getprop", "ro.build.version.release"});
        if (!rel.empty()) dev.android_version = rel;

        const std::string sdk = run_shell({"getprop", "ro.build.version.sdk"});
        if (!sdk.empty()) dev.api_level = std::atoi(sdk.c_str());

        const std::string wm = run_shell({"wm", "size"});
        if (!wm.empty()) {
            parse_wm_size_output(wm, dev);
        }

        const std::string disp = run_shell({"dumpsys", "display"});
        if (!disp.empty()) {
            parse_display_refresh_rates(disp, dev);
        }

        // Read-only codec capability inspection via dumpsys media.codec (fallback: media.player)
        std::string codec_dump = run_shell({"dumpsys", "media.codec"});
        if (codec_dump.empty()) {
            codec_dump = run_shell({"dumpsys", "media.player"});
        }
        if (!codec_dump.empty()) {
            dev.encoders = parse_media_codec_encoders(codec_dump);
            dev.codec_probe_state = dev.encoders.empty() ? CapabilityState::NotTested : CapabilityState::Detected;
        } else {
            dev.codec_probe_state = CapabilityState::NotTested;
            dev.note = "ADB shell could not read media.codec dump; full MediaCodecList query will run via LightCam.Android companion.";
        }
    }

    return result;
}

} // namespace lightcam::diagnostics
