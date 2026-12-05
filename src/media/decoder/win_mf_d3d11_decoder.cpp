#include "win_mf_d3d11_decoder.hpp"

#ifdef _WIN32

#include <windows.h>
#include <codecapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <objbase.h>
#include <wrl/client.h>

#include <chrono>
#include <cstring>
#include <deque>
#include <utility>

namespace lightcam::media {
namespace {

using Microsoft::WRL::ComPtr;

constexpr GUID kMfVideoFormatAv1 = {
    0x31305641, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}
};

constexpr GUID kGuidHevcVldMain = {
    0x5b11d51b, 0x2f4c, 0x4452, {0xbc, 0xc3, 0x09, 0xf2, 0xa1, 0x16, 0x0c, 0xc0}
};

constexpr GUID kGuidAv1VldProfile0 = {
    0xb8be4ccb, 0xcf53, 0x46ba, {0x8d, 0x59, 0xd6, 0xb8, 0xa6, 0xda, 0x5d, 0x2a}
};

GUID codec_to_mf_subtype(core::VideoCodec c) {
    switch (c) {
        case core::VideoCodec::H264: return MFVideoFormat_H264;
        case core::VideoCodec::HEVC: return MFVideoFormat_HEVC;
        case core::VideoCodec::AV1:  return kMfVideoFormatAv1;
    }
    return MFVideoFormat_H264;
}

GUID codec_to_d3d11_guid(core::VideoCodec c) {
    switch (c) {
        case core::VideoCodec::H264: return D3D11_DECODER_PROFILE_H264_VLD_NOFGT;
        case core::VideoCodec::HEVC: return kGuidHevcVldMain;
        case core::VideoCodec::AV1:  return kGuidAv1VldProfile0;
    }
    return D3D11_DECODER_PROFILE_H264_VLD_NOFGT;
}

std::string wide_to_utf8(const wchar_t* wstr) {
    if (!wstr || wstr[0] == L'\0') return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), len, nullptr, nullptr);
    return out;
}

} // namespace

struct WindowsMfD3D11Decoder::Impl {
    bool mf_started = false;
    bool com_owned = false;
    bool initialized = false;
    DecoderInitConfig config;
    WindowsDecoderRuntimeInfo runtime;
    DecoderTelemetry stats;

    ComPtr<ID3D11Device> d3d_device;
    ComPtr<ID3D11VideoDevice> video_device;
    ComPtr<IMFDXGIDeviceManager> dxgi_manager;
    UINT reset_token = 0;
    ComPtr<IMFTransform> mft;

    std::deque<DecodedVideoFrame> decoded_queue;
    static constexpr size_t kMaxDecodedQueue = 4;
    PixelFormat active_pixel_format = PixelFormat::NV12;
    core::Orientation last_orientation = core::Orientation::Landscape;
    core::ColorSpace last_color_space = core::ColorSpace::BT709;
    core::ColorRange last_color_range = core::ColorRange::Limited;
    uint64_t last_seq = 0;

    bool ensure_d3d_device(void* external_device) {
        if (external_device != nullptr) {
            d3d_device = static_cast<ID3D11Device*>(external_device);
        } else if (!d3d_device) {
            const D3D_FEATURE_LEVEL levels[] = {
                D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
            };
            D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
            ComPtr<ID3D11DeviceContext> ctx;
            const HRESULT hr = D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                levels, 4, D3D11_SDK_VERSION, &d3d_device, &fl, &ctx
            );
            if (FAILED(hr) || !d3d_device) {
                return false;
            }
        }

        ComPtr<ID3D10Multithread> mt;
        if (SUCCEEDED(d3d_device.As(&mt)) && mt) {
            mt->SetMultithreadProtected(TRUE);
        }
        d3d_device.As(&video_device);

        if (FAILED(MFCreateDXGIDeviceManager(&reset_token, &dxgi_manager)) || !dxgi_manager) {
            return false;
        }
        return SUCCEEDED(dxgi_manager->ResetDevice(d3d_device.Get(), reset_token));
    }

    // Hardening Fix #3: Preserve exact negotiated pixel format (NV12 vs P010); never mislabel P010 as NV12.
    bool configure_output_type() {
        if (!mft) return false;
        // Prefer NV12 first; accept P010 second and tag active_pixel_format accurately.
        for (const GUID& preferred : {MFVideoFormat_NV12, MFVideoFormat_P010}) {
            for (DWORD idx = 0;; ++idx) {
                ComPtr<IMFMediaType> out_type;
                const HRESULT hr = mft->GetOutputAvailableType(0, idx, &out_type);
                if (hr == MF_E_NO_MORE_TYPES || FAILED(hr)) break;
                GUID sub = {};
                if (SUCCEEDED(out_type->GetGUID(MF_MT_SUBTYPE, &sub)) && IsEqualGUID(sub, preferred)) {
                    if (SUCCEEDED(mft->SetOutputType(0, out_type.Get(), 0))) {
                        active_pixel_format = IsEqualGUID(sub, MFVideoFormat_P010) ? PixelFormat::P010 : PixelFormat::NV12;
                        UINT32 w = 0, h = 0;
                        if (SUCCEEDED(MFGetAttributeSize(out_type.Get(), MF_MT_FRAME_SIZE, &w, &h)) && w > 0 && h > 0) {
                            runtime.active_width = w;
                            runtime.active_height = h;
                        }
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // Hardening Fix #5: Restrict activation to synchronous MFTs (filtering out MF_TRANSFORM_ASYNC)
    // until a full IMFMediaEventGenerator asynchronous event loop is implemented.
    bool activate_mft(core::VideoCodec codec, bool try_hardware) {
        MFT_REGISTER_TYPE_INFO in_info = {MFMediaType_Video, codec_to_mf_subtype(codec)};
        const UINT32 flags = try_hardware
            ? (MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER)
            : (MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER);

        IMFActivate** activates = nullptr;
        UINT32 count = 0;
        if (FAILED(MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER, flags, &in_info, nullptr, &activates, &count)) || count == 0) {
            return false;
        }

        bool activated = false;
        for (UINT32 i = 0; i < count && !activated; ++i) {
            if (!activates[i]) continue;
            UINT32 is_async = 0;
            if (SUCCEEDED(activates[i]->GetUINT32(MF_TRANSFORM_ASYNC, &is_async)) && is_async != 0) {
                continue; // Skip async MFTs cleanly until IMFMediaEventGenerator loop is implemented.
            }
            ComPtr<IMFTransform> candidate;
            if (SUCCEEDED(activates[i]->ActivateObject(IID_PPV_ARGS(&candidate))) && candidate) {
                LPWSTR name = nullptr;
                UINT32 len = 0;
                if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &len)) && name) {
                    runtime.active_mft_name = wide_to_utf8(name);
                    CoTaskMemFree(name);
                }
                mft = candidate;
                activated = true;
            }
        }
        for (UINT32 i = 0; i < count; ++i) {
            if (activates[i]) activates[i]->Release();
        }
        CoTaskMemFree(activates);
        return activated;
    }

    void drain_mft_outputs() {
        if (!mft) return;
        for (int iter = 0; iter < 8; ++iter) {
            MFT_OUTPUT_STREAM_INFO osi = {};
            if (FAILED(mft->GetOutputStreamInfo(0, &osi))) break;

            MFT_OUTPUT_DATA_BUFFER odb = {};
            odb.dwStreamID = 0;

            ComPtr<IMFSample> local_sample;
            const bool mft_provides = (osi.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
            if (!mft_provides) {
                if (FAILED(MFCreateSample(&local_sample))) break;
                ComPtr<IMFMediaBuffer> buf;
                if (FAILED(MFCreateMemoryBuffer(osi.cbSize > 0 ? osi.cbSize : 4096, &buf))) break;
                local_sample->AddBuffer(buf.Get());
                odb.pSample = local_sample.Get();
            }

            DWORD status = 0;
            const HRESULT hr = mft->ProcessOutput(0, 1, &odb, &status);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
                break;
            }
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                configure_output_type();
                continue;
            }
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
                runtime.device_removed = true;
                runtime.last_error = "DXGI device removed during Media Foundation ProcessOutput.";
                ++stats.decode_errors;
                break;
            }
            if (FAILED(hr) || !odb.pSample) {
                ++stats.decode_errors;
                break;
            }

            DecodedVideoFrame frame;
            frame.sequence_number = last_seq;
            LONGLONG sample_time_100ns = 0;
            if (SUCCEEDED(odb.pSample->GetSampleTime(&sample_time_100ns)) && sample_time_100ns >= 0) {
                frame.monotonic_timestamp_us = static_cast<uint64_t>(sample_time_100ns / 10);
            }
            frame.width = runtime.active_width > 0 ? runtime.active_width : config.width;
            frame.height = runtime.active_height > 0 ? runtime.active_height : config.height;
            frame.pixel_format = active_pixel_format;
            frame.color_space = last_color_space;
            frame.color_range = last_color_range;
            frame.orientation = last_orientation;

            ComPtr<IMFMediaBuffer> out_buf;
            if (SUCCEEDED(odb.pSample->GetBufferByIndex(0, &out_buf)) && out_buf) {
                ComPtr<IMFDXGIBuffer> dxgi_buf;
                if (SUCCEEDED(out_buf.As(&dxgi_buf)) && dxgi_buf) {
                    ComPtr<ID3D11Texture2D> tex;
                    if (SUCCEEDED(dxgi_buf->GetResource(IID_PPV_ARGS(&tex))) && tex) {
                        // Hardening Fix #1: Explicit AddRef'd COM ownership via std::shared_ptr deleter.
                        ID3D11Texture2D* raw_tex = tex.Get();
                        raw_tex->AddRef();
                        frame.is_gpu_surface = true;
                        frame.gpu_surface_ref = std::shared_ptr<void>(raw_tex, [](void* p) {
                            if (p) static_cast<ID3D11Texture2D*>(p)->Release();
                        });
                    }
                } else {
                    // Hardening Fix #2: Extract functional CPU-decoded NV12/P010 planes for renderer upload.
                    BYTE* ptr = nullptr;
                    DWORD max_len = 0;
                    DWORD cur_len = 0;
                    if (SUCCEEDED(out_buf->Lock(&ptr, &max_len, &cur_len)) && ptr && cur_len > 0) {
                        std::vector<uint8_t> bytes(ptr, ptr + cur_len);
                        out_buf->Unlock();
                        frame.is_gpu_surface = false;
                        frame.stride_bytes = (active_pixel_format == PixelFormat::P010) ? (frame.width * 2U) : frame.width;
                        frame.cpu_plane_buffer = make_immutable_buffer(std::move(bytes));
                    }
                }
            }

            if (mft_provides && odb.pSample) {
                odb.pSample->Release();
            }

            if (decoded_queue.size() >= kMaxDecodedQueue) {
                decoded_queue.pop_front();
            }
            decoded_queue.push_back(std::move(frame));
            ++stats.frames_decoded;
        }
    }
};

WindowsMfD3D11Decoder::WindowsMfD3D11Decoder(void* shared_d3d11_device)
    : impl_(std::make_unique<Impl>()) {
    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    impl_->com_owned = SUCCEEDED(com_hr);
    impl_->mf_started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    impl_->ensure_d3d_device(shared_d3d11_device);
}

WindowsMfD3D11Decoder::~WindowsMfD3D11Decoder() {
    shutdown();
    if (impl_->mf_started) {
        MFShutdown();
    }
    if (impl_->com_owned) {
        CoUninitialize();
    }
}

DecoderBackendType WindowsMfD3D11Decoder::backend_type() const {
    return impl_->runtime.hardware_acceleration_active
        ? DecoderBackendType::D3D11Hardware
        : DecoderBackendType::MediaFoundation;
}

core::CapabilityState WindowsMfD3D11Decoder::capability_state() const {
    if (!impl_->mf_started) return core::CapabilityState::Unavailable;
    if (impl_->initialized && impl_->runtime.hardware_acceleration_active) return core::CapabilityState::Verified;
    return impl_->video_device ? core::CapabilityState::Detected : core::CapabilityState::Unavailable;
}

std::vector<core::VideoCodec> WindowsMfD3D11Decoder::supported_codecs() const {
    std::vector<core::VideoCodec> codecs;
    for (auto c : {core::VideoCodec::H264, core::VideoCodec::HEVC, core::VideoCodec::AV1}) {
        if (negotiate_codec(c, 1920, 1080)) {
            codecs.push_back(c);
        }
    }
    return codecs;
}

bool WindowsMfD3D11Decoder::negotiate_codec(core::VideoCodec codec, uint32_t width, uint32_t height) const {
    if (!impl_->video_device) return false;
    const GUID target = codec_to_d3d11_guid(codec);
    const UINT count = impl_->video_device->GetVideoDecoderProfileCount();
    bool listed = false;
    for (UINT i = 0; i < count; ++i) {
        GUID g = {};
        if (SUCCEEDED(impl_->video_device->GetVideoDecoderProfile(i, &g)) && IsEqualGUID(g, target)) {
            listed = true;
            break;
        }
    }
    if (!listed) return false;

    D3D11_VIDEO_DECODER_DESC desc = {};
    desc.Guid = target;
    desc.SampleWidth = width;
    desc.SampleHeight = height;
    desc.OutputFormat = DXGI_FORMAT_NV12;
    UINT cfg_count = 0;
    return SUCCEEDED(impl_->video_device->GetVideoDecoderConfigCount(&desc, &cfg_count)) && cfg_count > 0;
}

MediaStatus WindowsMfD3D11Decoder::initialize(const DecoderInitConfig& config) {
    shutdown();
    if (!impl_->mf_started) {
        return {false, "Media Foundation failed to initialize."};
    }
    impl_->config = config;
    impl_->runtime = WindowsDecoderRuntimeInfo{};
    impl_->runtime.active_width = config.width;
    impl_->runtime.active_height = config.height;

    const bool hw_supported = config.prefer_hardware && negotiate_codec(config.codec, config.width, config.height);
    if (hw_supported && impl_->activate_mft(config.codec, true)) {
        if (impl_->dxgi_manager && SUCCEEDED(impl_->mft->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, reinterpret_cast<ULONG_PTR>(impl_->dxgi_manager.Get())))) {
            impl_->runtime.hardware_acceleration_active = true;
        }
    }

    if (!impl_->mft) {
        if (!impl_->activate_mft(config.codec, false)) {
            return {false, "No compatible synchronous hardware or software Media Foundation decoder found."};
        }
        impl_->runtime.software_fallback_active = true;
    }

    if (config.low_latency) {
        ComPtr<IMFAttributes> attrs;
        if (SUCCEEDED(impl_->mft->GetAttributes(&attrs)) && attrs) {
            attrs->SetUINT32(CODECAPI_AVLowLatencyMode, TRUE);
        }
    }

    ComPtr<IMFMediaType> in_type;
    if (FAILED(MFCreateMediaType(&in_type))) return {false, "MFCreateMediaType failed."};
    in_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    in_type->SetGUID(MF_MT_SUBTYPE, codec_to_mf_subtype(config.codec));
    MFSetAttributeSize(in_type.Get(), MF_MT_FRAME_SIZE, config.width, config.height);

    if (FAILED(impl_->mft->SetInputType(0, in_type.Get(), 0))) {
        shutdown();
        return {false, "MFT SetInputType rejected requested codec/resolution."};
    }

    if (!impl_->configure_output_type()) {
        shutdown();
        return {false, "MFT SetOutputType could not negotiate NV12/P010 output."};
    }

    impl_->mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    impl_->mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    impl_->initialized = true;
    return {true, impl_->runtime.hardware_acceleration_active
        ? "Initialized Windows D3D11 Hardware Decoder (" + impl_->runtime.active_mft_name + ")."
        : "Initialized Windows Software Fallback Decoder (" + impl_->runtime.active_mft_name + ")."};
}

MediaStatus WindowsMfD3D11Decoder::submit_packet(const MediaPacket& packet) {
    if (!impl_->initialized || !impl_->mft) {
        return {false, "Decoder is not initialized."};
    }
    if (impl_->runtime.device_removed) {
        return {false, "DXGI device removed; call recover_from_device_loss()."};
    }
    if (!packet.payload || packet.payload->empty()) {
        ++impl_->stats.decode_errors;
        return {false, "Rejected empty media packet."};
    }

    const auto t0 = std::chrono::steady_clock::now();
    impl_->last_seq = packet.header.sequence_number;
    impl_->last_orientation = (packet.header.orientation == 1)
        ? core::Orientation::Portrait
        : core::Orientation::Landscape;
    impl_->last_color_space = ((packet.header.flags & FlagColorBT709) != 0)
        ? core::ColorSpace::BT709
        : core::ColorSpace::BT601;
    impl_->last_color_range = ((packet.header.flags & FlagColorFullRange) != 0)
        ? core::ColorRange::Full
        : core::ColorRange::Limited;

    ComPtr<IMFSample> sample;
    ComPtr<IMFMediaBuffer> buf;
    const DWORD sz = static_cast<DWORD>(packet.payload->size());
    if (FAILED(MFCreateSample(&sample)) || FAILED(MFCreateMemoryBuffer(sz, &buf))) {
        ++impl_->stats.decode_errors;
        return {false, "Failed to allocate Media Foundation input sample."};
    }

    BYTE* dst = nullptr;
    if (SUCCEEDED(buf->Lock(&dst, nullptr, nullptr)) && dst) {
        std::memcpy(dst, packet.payload->data(), sz);
        buf->Unlock();
        buf->SetCurrentLength(sz);
    }
    sample->AddBuffer(buf.Get());
    sample->SetSampleTime(static_cast<LONGLONG>(packet.header.monotonic_timestamp_us) * 10LL);
    if (packet.header.is_keyframe()) {
        sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
    }

    // Hardening Fix #4: Handle MF_E_NOTACCEPTING by draining output and retrying;
    // never silently drop or falsely report accepted if still full.
    HRESULT hr = impl_->mft->ProcessInput(0, sample.Get(), 0);
    if (hr == MF_E_NOTACCEPTING) {
        ++impl_->stats.backpressure_retries;
        impl_->drain_mft_outputs();
        hr = impl_->mft->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            return {false, "WOULD_BLOCK: MFT ProcessInput returned MF_E_NOTACCEPTING after drain; retry packet."};
        }
    }

    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        impl_->runtime.device_removed = true;
        ++impl_->stats.decode_errors;
        return {false, "DXGI device lost during ProcessInput."};
    }
    if (FAILED(hr)) {
        ++impl_->stats.decode_errors;
        return {false, "MFT ProcessInput failed."};
    }

    ++impl_->stats.packets_submitted;
    impl_->drain_mft_outputs();
    const auto t1 = std::chrono::steady_clock::now();
    impl_->stats.last_decode_time_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()
    );
    return {true, {}};
}

std::optional<DecodedVideoFrame> WindowsMfD3D11Decoder::retrieve_frame() {
    if (impl_->decoded_queue.empty()) return std::nullopt;
    auto frame = std::move(impl_->decoded_queue.front());
    impl_->decoded_queue.pop_front();
    return frame;
}

void WindowsMfD3D11Decoder::flush() {
    if (impl_->mft) {
        impl_->mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
    }
    impl_->decoded_queue.clear();
}

void WindowsMfD3D11Decoder::shutdown() {
    if (impl_->mft) {
        impl_->mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        impl_->mft.Reset();
    }
    impl_->decoded_queue.clear();
    impl_->initialized = false;
}

DecoderTelemetry WindowsMfD3D11Decoder::telemetry() const { return impl_->stats; }
WindowsDecoderRuntimeInfo WindowsMfD3D11Decoder::runtime_info() const { return impl_->runtime; }

MediaStatus WindowsMfD3D11Decoder::recover_from_device_loss(void* new_d3d11_device) {
    shutdown();
    impl_->d3d_device.Reset();
    impl_->video_device.Reset();
    impl_->dxgi_manager.Reset();
    impl_->runtime.device_removed = false;
    if (!impl_->ensure_d3d_device(new_d3d11_device)) {
        return {false, "Failed to recreate D3D11 device after device loss."};
    }
    return initialize(impl_->config);
}

} // namespace lightcam::media

#else

namespace lightcam::media {

struct WindowsMfD3D11Decoder::Impl {
    WindowsDecoderRuntimeInfo runtime;
    DecoderTelemetry stats;
};

WindowsMfD3D11Decoder::WindowsMfD3D11Decoder(void*) : impl_(std::make_unique<Impl>()) {
    impl_->runtime.last_error = "NOT_TESTED: Windows Media Foundation + D3D11 decoder requires Windows 10/11.";
}
WindowsMfD3D11Decoder::~WindowsMfD3D11Decoder() = default;

DecoderBackendType WindowsMfD3D11Decoder::backend_type() const { return DecoderBackendType::D3D11Hardware; }
core::CapabilityState WindowsMfD3D11Decoder::capability_state() const { return core::CapabilityState::NotTested; }
std::vector<core::VideoCodec> WindowsMfD3D11Decoder::supported_codecs() const { return {}; }
MediaStatus WindowsMfD3D11Decoder::initialize(const DecoderInitConfig&) {
    return {false, "NOT_TESTED: WindowsMfD3D11Decoder is unavailable on non-Windows host."};
}
bool WindowsMfD3D11Decoder::negotiate_codec(core::VideoCodec, uint32_t, uint32_t) const { return false; }
MediaStatus WindowsMfD3D11Decoder::submit_packet(const MediaPacket&) {
    return {false, "NOT_TESTED: WindowsMfD3D11Decoder is unavailable on non-Windows host."};
}
std::optional<DecodedVideoFrame> WindowsMfD3D11Decoder::retrieve_frame() { return std::nullopt; }
void WindowsMfD3D11Decoder::flush() {}
void WindowsMfD3D11Decoder::shutdown() {}
DecoderTelemetry WindowsMfD3D11Decoder::telemetry() const { return impl_->stats; }
WindowsDecoderRuntimeInfo WindowsMfD3D11Decoder::runtime_info() const { return impl_->runtime; }
MediaStatus WindowsMfD3D11Decoder::recover_from_device_loss(void*) {
    return {false, "NOT_TESTED: WindowsMfD3D11Decoder is unavailable on non-Windows host."};
}

} // namespace lightcam::media

#endif
