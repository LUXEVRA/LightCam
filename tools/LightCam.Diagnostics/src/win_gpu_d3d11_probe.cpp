#include "win_gpu_d3d11_probe.hpp"

#ifdef _WIN32

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <iterator>
#include <tuple>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace lightcam::diagnostics {
namespace {

using Microsoft::WRL::ComPtr;

// Explicit GUID fallbacks so older Windows 10 SDKs still compile cleanly.
constexpr GUID kGuidAv1VldProfile0 = {
    0xb8be4ccb, 0xcf53, 0x46ba, {0x8d, 0x59, 0xd6, 0xb8, 0xa6, 0xda, 0x5d, 0x2a}
};

constexpr GUID kGuidHevcVldMain = {
    0x5b11d51b, 0x2f4c, 0x4452, {0xbc, 0xc3, 0x09, 0xf2, 0xa1, 0x16, 0x0c, 0xc0}
};

constexpr GUID kGuidHevcVldMain10 = {
    0x107af0e0, 0xef1a, 0x4d19, {0xab, 0xa8, 0x67, 0xa1, 0x63, 0x07, 0x3d, 0x13}
};

std::string wide_to_utf8(const wchar_t* wstr) {
    if (wstr == nullptr || wstr[0] == L'\0') {
        return {};
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return {};
    }
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), len, nullptr, nullptr);
    return out;
}

std::string feature_level_to_string(D3D_FEATURE_LEVEL fl) {
    switch (fl) {
        case D3D_FEATURE_LEVEL_12_1: return "12_1";
        case D3D_FEATURE_LEVEL_12_0: return "12_0";
        case D3D_FEATURE_LEVEL_11_1: return "11_1";
        case D3D_FEATURE_LEVEL_11_0: return "11_0";
        case D3D_FEATURE_LEVEL_10_1: return "10_1";
        case D3D_FEATURE_LEVEL_10_0: return "10_0";
        default: return "Other";
    }
}

std::string format_driver_version(LARGE_INTEGER umd_version) {
    const uint64_t v = static_cast<uint64_t>(umd_version.QuadPart);
    const uint16_t product = static_cast<uint16_t>((v >> 48) & 0xFFFF);
    const uint16_t version = static_cast<uint16_t>((v >> 32) & 0xFFFF);
    const uint16_t subversion = static_cast<uint16_t>((v >> 16) & 0xFFFF);
    const uint16_t build = static_cast<uint16_t>(v & 0xFFFF);
    char buf[64] = {};
    std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", product, version, subversion, build);
    return std::string(buf);
}

std::vector<MonitorModeInfo> probe_adapter_monitors(IDXGIAdapter1* adapter) {
    std::vector<MonitorModeInfo> monitors;
    for (UINT out_idx = 0;; ++out_idx) {
        ComPtr<IDXGIOutput> output;
        if (FAILED(adapter->EnumOutputs(out_idx, &output)) || !output) {
            break;
        }
        DXGI_OUTPUT_DESC out_desc = {};
        output->GetDesc(&out_desc);

        MonitorModeInfo mon;
        mon.output_name = wide_to_utf8(out_desc.DeviceName);

        UINT mode_count = 0;
        const DXGI_FORMAT fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
        if (SUCCEEDED(output->GetDisplayModeList(fmt, 0, &mode_count, nullptr)) && mode_count > 0) {
            std::vector<DXGI_MODE_DESC> modes(mode_count);
            if (SUCCEEDED(output->GetDisplayModeList(fmt, 0, &mode_count, modes.data()))) {
                for (const auto& m : modes) {
                    const double hz = (m.RefreshRate.Denominator > 0)
                        ? static_cast<double>(m.RefreshRate.Numerator) / static_cast<double>(m.RefreshRate.Denominator)
                        : 0.0;
                    if (m.Width * m.Height > mon.max_width * mon.max_height) {
                        mon.max_width = m.Width;
                        mon.max_height = m.Height;
                    }
                    if (hz > mon.max_refresh_hz) {
                        mon.max_refresh_hz = hz;
                    }
                    if (m.Width >= 1920 && m.Height >= 1080 && hz >= 59.0) mon.supports_1080p60 = true;
                    if (m.Width >= 2560 && m.Height >= 1440 && hz >= 59.0) mon.supports_1440p60 = true;
                    if (m.Width >= 3840 && m.Height >= 2160 && hz >= 29.0) mon.supports_4k30 = true;
                    if (m.Width >= 3840 && m.Height >= 2160 && hz >= 59.0) mon.supports_4k60 = true;
                }
            }
        }
        monitors.push_back(std::move(mon));
    }
    return monitors;
}

D3D11CodecDecodeInfo test_d3d11_codec_profile(
    ID3D11VideoDevice* video_dev,
    const std::vector<GUID>& driver_profiles,
    const std::string& codec_name,
    const GUID& target_guid,
    DXGI_FORMAT primary_format) {

    D3D11CodecDecodeInfo result;
    result.codec_name = codec_name;

    const bool profile_listed = std::any_of(
        driver_profiles.begin(),
        driver_profiles.end(),
        [&](const GUID& g) { return IsEqualGUID(g, target_guid) != 0; }
    );

    if (!profile_listed) {
        result.profile_state = CapabilityState::Unavailable;
        result.detail = "Decoder profile GUID not exposed by installed D3D11 driver.";
        for (const auto& [label, w, h] : std::vector<std::tuple<std::string, uint32_t, uint32_t>>{
                 {"1080p", 1920, 1080}, {"1440p", 2560, 1440}, {"2160p", 3840, 2160}}) {
            result.resolution_checks.push_back({label, w, h, CapabilityState::Unavailable, 0, "Profile absent"});
        }
        return result;
    }

    BOOL nv12_ok = FALSE;
    BOOL p010_ok = FALSE;
    video_dev->CheckVideoDecoderFormat(&target_guid, DXGI_FORMAT_NV12, &nv12_ok);
    video_dev->CheckVideoDecoderFormat(&target_guid, DXGI_FORMAT_P010, &p010_ok);
    result.nv12_format_supported = (nv12_ok == TRUE);
    result.p010_format_supported = (p010_ok == TRUE);

    const DXGI_FORMAT check_fmt = (primary_format == DXGI_FORMAT_P010 && result.p010_format_supported)
        ? DXGI_FORMAT_P010
        : DXGI_FORMAT_NV12;

    bool any_verified = false;
    const std::vector<std::tuple<std::string, uint32_t, uint32_t>> targets = {
        {"1080p", 1920, 1080},
        {"1440p", 2560, 1440},
        {"2160p", 3840, 2160}
    };

    for (const auto& [label, w, h] : targets) {
        CodecResolutionCheck chk;
        chk.profile_label = label;
        chk.width = w;
        chk.height = h;

        D3D11_VIDEO_DECODER_DESC desc = {};
        desc.Guid = target_guid;
        desc.SampleWidth = w;
        desc.SampleHeight = h;
        desc.OutputFormat = check_fmt;

        UINT cfg_count = 0;
        const HRESULT hr = video_dev->GetVideoDecoderConfigCount(&desc, &cfg_count);
        if (SUCCEEDED(hr) && cfg_count > 0) {
            chk.state = CapabilityState::Verified;
            chk.decoder_config_count = cfg_count;
            chk.detail = "Driver returned " + std::to_string(cfg_count) + " valid D3D11 decoder config(s).";
            any_verified = true;
        } else {
            chk.state = CapabilityState::Unavailable;
            chk.decoder_config_count = 0;
            chk.detail = "Driver returned 0 configs or rejected resolution/format.";
        }
        result.resolution_checks.push_back(std::move(chk));
    }

    result.profile_state = any_verified ? CapabilityState::Verified : CapabilityState::Detected;
    result.detail = any_verified
        ? "Profile exposed and validated via ID3D11VideoDevice::GetVideoDecoderConfigCount."
        : "Profile GUID listed by driver, but no valid NV12/P010 decoder configurations were returned.";
    return result;
}

} // namespace

std::vector<GpuAdapterInfo> probe_windows_gpus_and_d3d11() {
    std::vector<GpuAdapterInfo> gpus;

    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) {
        return gpus;
    }

    for (UINT idx = 0;; ++idx) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(idx, &adapter)) || !adapter) {
            break;
        }

        DXGI_ADAPTER_DESC1 desc = {};
        if (FAILED(adapter->GetDesc1(&desc))) {
            continue;
        }

        GpuAdapterInfo info;
        info.adapter_index = idx;
        info.description = wide_to_utf8(desc.Description);
        info.vendor_id = desc.VendorId;
        info.device_id = desc.DeviceId;
        info.dedicated_vram_mb = static_cast<uint64_t>(desc.DedicatedVideoMemory) / (1024ULL * 1024ULL);
        info.shared_system_mem_mb = static_cast<uint64_t>(desc.SharedSystemMemory) / (1024ULL * 1024ULL);
        info.luid_value = (static_cast<uint64_t>(static_cast<uint32_t>(desc.AdapterLuid.HighPart)) << 32) |
                          static_cast<uint64_t>(desc.AdapterLuid.LowPart);
        info.is_software_adapter = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;

        LARGE_INTEGER umd_ver = {};
        if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd_ver))) {
            info.driver_version = format_driver_version(umd_ver);
        }

        info.monitors = probe_adapter_monitors(adapter.Get());

        // Create a lightweight D3D11 device on this exact adapter to query ID3D11VideoDevice.
        const D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0
        };
        D3D_FEATURE_LEVEL actual_fl = D3D_FEATURE_LEVEL_11_0;
        ComPtr<ID3D11Device> d3d_dev;
        ComPtr<ID3D11DeviceContext> d3d_ctx;

        HRESULT hr = D3D11CreateDevice(
            adapter.Get(),
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
            levels,
            static_cast<UINT>(std::size(levels)),
            D3D11_SDK_VERSION,
            &d3d_dev,
            &actual_fl,
            &d3d_ctx
        );

        if (FAILED(hr) || !d3d_dev) {
            info.d3d11_video_probe_state = CapabilityState::Unavailable;
            info.note = "D3D11CreateDevice with VIDEO_SUPPORT failed on this adapter.";
            gpus.push_back(std::move(info));
            continue;
        }

        info.d3d11_feature_level = feature_level_to_string(actual_fl);

        ComPtr<ID3D11VideoDevice> video_dev;
        if (FAILED(d3d_dev.As(&video_dev)) || !video_dev) {
            info.d3d11_video_probe_state = CapabilityState::Unavailable;
            info.note = "ID3D11VideoDevice interface not supported by driver.";
            gpus.push_back(std::move(info));
            continue;
        }

        const UINT profile_count = video_dev->GetVideoDecoderProfileCount();
        info.total_d3d11_decoder_profiles = profile_count;
        std::vector<GUID> driver_profiles;
        driver_profiles.reserve(profile_count);
        for (UINT p = 0; p < profile_count; ++p) {
            GUID g = {};
            if (SUCCEEDED(video_dev->GetVideoDecoderProfile(p, &g))) {
                driver_profiles.push_back(g);
            }
        }

        info.d3d11_decoders.push_back(test_d3d11_codec_profile(
            video_dev.Get(), driver_profiles, "H.264", D3D11_DECODER_PROFILE_H264_VLD_NOFGT, DXGI_FORMAT_NV12));
        info.d3d11_decoders.push_back(test_d3d11_codec_profile(
            video_dev.Get(), driver_profiles, "HEVC_MAIN", kGuidHevcVldMain, DXGI_FORMAT_NV12));
        info.d3d11_decoders.push_back(test_d3d11_codec_profile(
            video_dev.Get(), driver_profiles, "HEVC_MAIN10", kGuidHevcVldMain10, DXGI_FORMAT_P010));
        info.d3d11_decoders.push_back(test_d3d11_codec_profile(
            video_dev.Get(), driver_profiles, "AV1", kGuidAv1VldProfile0, DXGI_FORMAT_NV12));

        info.d3d11_video_probe_state = CapabilityState::Verified;
        info.note = "D3D11 hardware video profiles queried live from installed driver.";
        gpus.push_back(std::move(info));
    }

    return gpus;
}

} // namespace lightcam::diagnostics

#else

namespace lightcam::diagnostics {

std::vector<GpuAdapterInfo> probe_windows_gpus_and_d3d11() {
    return {};
}

} // namespace lightcam::diagnostics

#endif
