#include "win_mf_probe.hpp"

#ifdef _WIN32

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <objbase.h>
#include <wrl/client.h>

#include <string>
#include <utility>
#include <vector>

namespace lightcam::diagnostics {
namespace {

using Microsoft::WRL::ComPtr;

// Safe fallback GUID for AV1 in case an older Windows 10 SDK is installed.
constexpr GUID kMfVideoFormatAv1 = {
    0x31305641, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}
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

MediaFoundationCodecInfo query_mft_for_adapter(
    uint64_t adapter_luid,
    const std::string& codec_name,
    const GUID& subtype,
    bool is_decoder) {

    MediaFoundationCodecInfo info;
    info.codec_name = codec_name;
    info.direction = is_decoder ? "DECODER" : "ENCODER";

    const GUID category = is_decoder ? MFT_CATEGORY_VIDEO_DECODER : MFT_CATEGORY_VIDEO_ENCODER;
    MFT_REGISTER_TYPE_INFO type_info = {MFMediaType_Video, subtype};
    const MFT_REGISTER_TYPE_INFO* in_type = is_decoder ? &type_info : nullptr;
    const MFT_REGISTER_TYPE_INFO* out_type = is_decoder ? nullptr : &type_info;

    ComPtr<IMFAttributes> attrs;
    if (SUCCEEDED(MFCreateAttributes(&attrs, 1)) && attrs) {
        LUID luid = {};
        luid.LowPart = static_cast<DWORD>(adapter_luid & 0xFFFFFFFFULL);
        luid.HighPart = static_cast<LONG>((adapter_luid >> 32) & 0xFFFFFFFFULL);
        attrs->SetBlob(MFT_ENUM_ADAPTER_LUID, reinterpret_cast<const UINT8*>(&luid), sizeof(LUID));
    }

    IMFActivate** activates = nullptr;
    UINT32 count = 0;
    const UINT32 flags = MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER;

    HRESULT hr = MFTEnum2(category, flags, in_type, out_type, attrs.Get(), &activates, &count);
    if (FAILED(hr)) {
        info.state = CapabilityState::NotTested;
        info.detail = "MFTEnum2 returned error HRESULT.";
        return info;
    }

    info.hardware_mft_count = count;
    for (UINT32 i = 0; i < count; ++i) {
        if (activates[i] != nullptr) {
            LPWSTR name = nullptr;
            UINT32 name_len = 0;
            if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &name_len)) && name) {
                info.friendly_names.push_back(wide_to_utf8(name));
                CoTaskMemFree(name);
            }
            activates[i]->Release();
        }
    }
    CoTaskMemFree(activates);

    if (count > 0) {
        info.state = CapabilityState::Detected;
        info.detail = "Hardware MFT enumerated via MFTEnum2 bound to adapter LUID.";
    } else {
        info.state = CapabilityState::Unavailable;
        info.detail = "No hardware MFT registered for this adapter and codec.";
    }
    return info;
}

} // namespace

void probe_media_foundation_codecs(std::vector<GpuAdapterInfo>& gpus) {
    if (gpus.empty()) {
        return;
    }

    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool com_owned = SUCCEEDED(com_hr);

    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        for (auto& gpu : gpus) {
            gpu.mf_hardware_codecs.push_back({"H.264", "DECODER", CapabilityState::NotTested, 0, {}, "MFStartup failed"});
            gpu.mf_hardware_codecs.push_back({"HEVC", "DECODER", CapabilityState::NotTested, 0, {}, "MFStartup failed"});
            gpu.mf_hardware_codecs.push_back({"AV1", "DECODER", CapabilityState::NotTested, 0, {}, "MFStartup failed"});
        }
        if (com_owned) {
            CoUninitialize();
        }
        return;
    }

    const std::vector<std::pair<std::string, GUID>> codecs = {
        {"H.264", MFVideoFormat_H264},
        {"HEVC", MFVideoFormat_HEVC},
        {"AV1", kMfVideoFormatAv1}
    };

    for (auto& gpu : gpus) {
        for (const auto& [name, guid] : codecs) {
            gpu.mf_hardware_codecs.push_back(query_mft_for_adapter(gpu.luid_value, name, guid, true));
            gpu.mf_hardware_codecs.push_back(query_mft_for_adapter(gpu.luid_value, name, guid, false));
        }
    }

    MFShutdown();
    if (com_owned) {
        CoUninitialize();
    }
}

} // namespace lightcam::diagnostics

#else

namespace lightcam::diagnostics {

void probe_media_foundation_codecs(std::vector<GpuAdapterInfo>&) {}

} // namespace lightcam::diagnostics

#endif
