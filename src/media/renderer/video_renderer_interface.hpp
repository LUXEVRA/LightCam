#pragma once

#include "core/capability_state.hpp"
#include "media/decoder/video_decoder_interface.hpp"

#include <cstdint>
#include <string>

namespace lightcam::media {

enum class RendererBackendType {
    D3D11Renderer,
    OpenGLFallback
};

inline std::string to_string(RendererBackendType b) {
    switch (b) {
        case RendererBackendType::D3D11Renderer:  return "Direct3D 11";
        case RendererBackendType::OpenGLFallback: return "OpenGL Fallback";
    }
    return "Direct3D 11";
}

struct RendererInitConfig {
    void* native_window_handle = nullptr; // HWND on Windows
    uint32_t viewport_width = 1920;
    uint32_t viewport_height = 1080;
    bool vsync_enabled = false;           // Off in LOW LATENCY mode when supported
    bool preserve_aspect_ratio = true;
};

struct RendererTelemetry {
    uint64_t frames_presented = 0;
    uint64_t present_errors = 0;
    uint64_t last_render_time_us = 0;
};

// Portable abstract video renderer interface supporting GPU-surface presentation
// (e.g., D3D11 NV12 shader path preserving BT.601/BT.709 without CPU copies).
class IVideoRenderer {
public:
    virtual ~IVideoRenderer() = default;

    virtual RendererBackendType backend_type() const = 0;
    virtual core::CapabilityState capability_state() const = 0;
    virtual bool supports_zero_copy_gpu_surfaces() const = 0;

    virtual MediaStatus initialize(const RendererInitConfig& config) = 0;
    virtual MediaStatus resize_surface(uint32_t width, uint32_t height) = 0;
    virtual MediaStatus render_frame(const DecodedVideoFrame& frame) = 0;
    virtual void shutdown() = 0;
    virtual RendererTelemetry telemetry() const = 0;
};

// Clearly labelled placeholder backend for non-Windows or pre-implementation builds.
class PlaceholderRendererBackend final : public IVideoRenderer {
public:
    explicit PlaceholderRendererBackend(RendererBackendType backend)
        : backend_(backend) {}

    RendererBackendType backend_type() const override { return backend_; }
    core::CapabilityState capability_state() const override { return core::CapabilityState::NotTested; }
    bool supports_zero_copy_gpu_surfaces() const override { return false; }

    MediaStatus initialize(const RendererInitConfig&) override {
        return {false, to_string(backend_) + " renderer backend is a Milestone 3 placeholder (NOT TESTED on this host)."};
    }
    MediaStatus resize_surface(uint32_t, uint32_t) override {
        return {false, to_string(backend_) + " surface management not implemented in Milestone 3."};
    }
    MediaStatus render_frame(const DecodedVideoFrame&) override {
        return {false, to_string(backend_) + " rendering not implemented in Milestone 3."};
    }
    void shutdown() override {}
    RendererTelemetry telemetry() const override { return {}; }

private:
    RendererBackendType backend_;
};

} // namespace lightcam::media
