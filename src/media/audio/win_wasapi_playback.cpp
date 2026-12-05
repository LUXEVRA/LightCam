#include "win_wasapi_playback.hpp"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <wrl/client.h>

namespace lightcam::media {

using Microsoft::WRL::ComPtr;

struct WindowsWasapiPlayback::Impl {
    bool initialized = false;
    bool muted = false;
    float volume = 1.0f;
    uint32_t buffer_frames = 0;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render_client;
};

WindowsWasapiPlayback::WindowsWasapiPlayback() : impl_(std::make_unique<Impl>()) {}
WindowsWasapiPlayback::~WindowsWasapiPlayback() { shutdown(); }

core::CapabilityState WindowsWasapiPlayback::capability_state() const {
    return impl_->initialized ? core::CapabilityState::Verified : core::CapabilityState::Detected;
}

bool WindowsWasapiPlayback::initialize(uint32_t sample_rate_hz, uint16_t channels) {
    shutdown();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&impl_->enumerator)))) {
        return false;
    }
    if (FAILED(impl_->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &impl_->device))) {
        return false;
    }
    if (FAILED(impl_->device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(impl_->client.GetAddressOf())))) {
        return false;
    }

    WAVEFORMATEX wfx = {};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = channels;
    wfx.nSamplesPerSec = sample_rate_hz;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = static_cast<WORD>(channels * 2);
    wfx.nAvgBytesPerSec = sample_rate_hz * wfx.nBlockAlign;

    // 40 ms shared-mode buffer for low latency
    const REFERENCE_TIME buf_dur = 400000;
    if (FAILED(impl_->client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, buf_dur, 0, &wfx, nullptr))) {
        shutdown();
        return false;
    }
    if (FAILED(impl_->client->GetBufferSize(&impl_->buffer_frames)) ||
        FAILED(impl_->client->GetService(IID_PPV_ARGS(&impl_->render_client))) ||
        FAILED(impl_->client->Start())) {
        shutdown();
        return false;
    }
    impl_->initialized = true;
    return true;
}

bool WindowsWasapiPlayback::submit_audio(const AudioPacket& packet) {
    if (!impl_->initialized || !packet.payload || packet.payload->empty()) return false;
    UINT32 padding = 0;
    if (FAILED(impl_->client->GetCurrentPadding(&padding))) return false;
    const UINT32 avail = impl_->buffer_frames - padding;
    const UINT32 frames = std::min<UINT32>(avail, packet.frame_samples_per_channel);
    if (frames == 0) return false;

    BYTE* dst = nullptr;
    if (FAILED(impl_->render_client->GetBuffer(frames, &dst)) || !dst) return false;
    const size_t bytes_to_copy = std::min<size_t>(packet.payload->size(), static_cast<size_t>(frames) * packet.channel_count * 2U);
    if (impl_->muted) {
        std::memset(dst, 0, bytes_to_copy);
    } else {
        std::memcpy(dst, packet.payload->data(), bytes_to_copy);
    }
    impl_->render_client->ReleaseBuffer(frames, impl_->muted ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
    return true;
}

void WindowsWasapiPlayback::shutdown() {
    if (impl_->client) impl_->client->Stop();
    impl_->render_client.Reset();
    impl_->client.Reset();
    impl_->device.Reset();
    impl_->enumerator.Reset();
    impl_->initialized = false;
}

void WindowsWasapiPlayback::set_volume(float v) noexcept { impl_->volume = std::clamp(v, 0.0f, 1.0f); }
void WindowsWasapiPlayback::set_muted(bool m) noexcept { impl_->muted = m; }
bool WindowsWasapiPlayback::is_muted() const noexcept { return impl_->muted; }

} // namespace lightcam::media

#else

namespace lightcam::media {

struct WindowsWasapiPlayback::Impl {
    bool muted = false;
    float volume = 1.0f;
};

WindowsWasapiPlayback::WindowsWasapiPlayback() : impl_(std::make_unique<Impl>()) {}
WindowsWasapiPlayback::~WindowsWasapiPlayback() = default;
core::CapabilityState WindowsWasapiPlayback::capability_state() const { return core::CapabilityState::NotTested; }
bool WindowsWasapiPlayback::initialize(uint32_t, uint16_t) { return false; }
bool WindowsWasapiPlayback::submit_audio(const AudioPacket&) { return false; }
void WindowsWasapiPlayback::shutdown() {}
void WindowsWasapiPlayback::set_volume(float v) noexcept { impl_->volume = std::clamp(v, 0.0f, 1.0f); }
void WindowsWasapiPlayback::set_muted(bool m) noexcept { impl_->muted = m; }
bool WindowsWasapiPlayback::is_muted() const noexcept { return impl_->muted; }

} // namespace lightcam::media

#endif
