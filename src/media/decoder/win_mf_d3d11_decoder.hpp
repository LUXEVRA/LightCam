#pragma once

#include "media/decoder/video_decoder_interface.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lightcam::media {

struct WindowsDecoderRuntimeInfo {
    bool hardware_acceleration_active = false;
    bool software_fallback_active = false;
    bool device_removed = false;
    uint32_t active_width = 0;
    uint32_t active_height = 0;
    std::string active_mft_name;
    std::string last_error;
};

// Actual Windows Media Foundation + Direct3D 11 hardware-accelerated video decoder.
// - Supports H.264, HEVC, and AV1 (queried live via ID3D11VideoDevice & MFTEnum2; never assumed).
// - Prefers GPU-resident ID3D11Texture2D NV12 surfaces via IMFDXGIDeviceManager (zero CPU copy).
// - Falls back cleanly to software MFT when hardware decode is unavailable or fails.
// - Handles stream config changes, keyframes, resolution/orientation switches, and DXGI device loss.
// - On non-Windows hosts (Linux CI), compiles cleanly and honestly reports CapabilityState::NotTested.
class WindowsMfD3D11Decoder final : public IVideoDecoder {
public:
    // Optional external ID3D11Device* (passed as void* to keep header portable) enables
    // direct zero-copy texture sharing with WindowsD3D11Renderer.
    explicit WindowsMfD3D11Decoder(void* shared_d3d11_device = nullptr);
    ~WindowsMfD3D11Decoder() override;

    WindowsMfD3D11Decoder(const WindowsMfD3D11Decoder&) = delete;
    WindowsMfD3D11Decoder& operator=(const WindowsMfD3D11Decoder&) = delete;

    DecoderBackendType backend_type() const override;
    core::CapabilityState capability_state() const override;
    std::vector<core::VideoCodec> supported_codecs() const override;

    MediaStatus initialize(const DecoderInitConfig& config) override;
    bool negotiate_codec(core::VideoCodec codec, uint32_t width, uint32_t height) const override;
    MediaStatus submit_packet(const MediaPacket& packet) override;
    std::optional<DecodedVideoFrame> retrieve_frame() override;
    void flush() override;
    void shutdown() override;
    DecoderTelemetry telemetry() const override;

    WindowsDecoderRuntimeInfo runtime_info() const;
    MediaStatus recover_from_device_loss(void* new_d3d11_device = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lightcam::media
