#pragma once

#include "media/renderer/video_renderer_interface.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace lightcam::media {

struct RenderViewportRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

// Pure portable aspect-ratio letterbox/pillarbox viewport calculator (unit-tested on Linux & Windows).
RenderViewportRect compute_aspect_fitted_viewport(
    uint32_t source_width,
    uint32_t source_height,
    uint32_t viewport_width,
    uint32_t viewport_height,
    bool preserve_aspect_ratio = true);

// Clean surface host abstraction for future Qt 6 QWidget::winId() (HWND) integration.
class IRenderSurfaceHost {
public:
    virtual ~IRenderSurfaceHost() = default;
    virtual void* native_window_handle() const = 0;
    virtual uint32_t surface_width() const = 0;
    virtual uint32_t surface_height() const = 0;
};

// Actual Direct3D 11 NV12 Shader Renderer (BT.601 / BT.709 color preservation,
// aspect-ratio fitting, resize, fullscreen, portrait/landscape, device-loss recovery).
// On non-Windows hosts (Linux CI), compiles cleanly and reports CapabilityState::NotTested.
class WindowsD3D11Renderer final : public IVideoRenderer {
public:
    WindowsD3D11Renderer();
    ~WindowsD3D11Renderer() override;

    WindowsD3D11Renderer(const WindowsD3D11Renderer&) = delete;
    WindowsD3D11Renderer& operator=(const WindowsD3D11Renderer&) = delete;

    RendererBackendType backend_type() const override { return RendererBackendType::D3D11Renderer; }
    core::CapabilityState capability_state() const override;
    bool supports_zero_copy_gpu_surfaces() const override;

    MediaStatus initialize(const RendererInitConfig& config) override;
    MediaStatus resize_surface(uint32_t width, uint32_t height) override;
    MediaStatus render_frame(const DecodedVideoFrame& frame) override;
    void shutdown() override;
    RendererTelemetry telemetry() const override;

    MediaStatus set_fullscreen(bool fullscreen);
    MediaStatus handle_device_loss();
    // Exposes ID3D11Device* (as void*) so WindowsMfD3D11Decoder shares the exact same GPU device.
    void* native_d3d11_device() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lightcam::media
