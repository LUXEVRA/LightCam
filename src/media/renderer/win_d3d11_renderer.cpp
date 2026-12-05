#include "win_d3d11_renderer.hpp"

#include <algorithm>

namespace lightcam::media {

RenderViewportRect compute_aspect_fitted_viewport(
    uint32_t source_width,
    uint32_t source_height,
    uint32_t viewport_width,
    uint32_t viewport_height,
    bool preserve_aspect_ratio) {

    if (viewport_width == 0 || viewport_height == 0) {
        return {0.0f, 0.0f, 0.0f, 0.0f};
    }
    if (!preserve_aspect_ratio || source_width == 0 || source_height == 0) {
        return {0.0f, 0.0f, static_cast<float>(viewport_width), static_cast<float>(viewport_height)};
    }

    const float src_aspect = static_cast<float>(source_width) / static_cast<float>(source_height);
    const float vp_aspect = static_cast<float>(viewport_width) / static_cast<float>(viewport_height);

    if (src_aspect > vp_aspect) {
        const float w = static_cast<float>(viewport_width);
        const float h = w / src_aspect;
        const float y = (static_cast<float>(viewport_height) - h) * 0.5f;
        return {0.0f, y, w, h};
    }
    const float h = static_cast<float>(viewport_height);
    const float w = h * src_aspect;
    const float x = (static_cast<float>(viewport_width) - w) * 0.5f;
    return {x, 0.0f, w, h};
}

} // namespace lightcam::media

#ifdef _WIN32

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <chrono>
#include <cstring>

namespace lightcam::media {
namespace {

using Microsoft::WRL::ComPtr;

// Single-pass fullscreen triangle NV12/P010 YUV -> RGB HLSL shader with exact
// BT.601 / BT.709 AND Limited / Full color-range transformations (Fix #6).
constexpr const char* kNv12ShaderHlsl = R"(
cbuffer ColorParams : register(b0) {
    uint color_space; // 0 = BT.601, 1 = BT.709
    uint color_range; // 0 = Limited (16..235 / 16..240), 1 = Full (0..255)
    uint pad0;
    uint pad1;
};

struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = uv;
    o.pos = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return o;
}

Texture2D<float>  tex_y  : register(t0);
Texture2D<float2> tex_uv : register(t1);
SamplerState      samp   : register(s0);

float4 PSMain(VSOut i) : SV_TARGET {
    float y  = tex_y.Sample(samp, i.uv);
    float2 uv = tex_uv.Sample(samp, i.uv);

    float yp, u, v;
    if (color_range == 1) {
        // Full range (0..255)
        yp = y;
        u  = uv.x - 0.5f;
        v  = uv.y - 0.5f;
    } else {
        // Limited studio range (Y: 16..235, UV: 16..240)
        yp = (y - 16.0f / 255.0f) * (255.0f / 219.0f);
        u  = (uv.x - 128.0f / 255.0f) * (255.0f / 224.0f);
        v  = (uv.y - 128.0f / 255.0f) * (255.0f / 224.0f);
    }

    float3 rgb;
    if (color_space == 1) {
        // ITU-R BT.709
        rgb.r = yp + 1.5748f * v;
        rgb.g = yp - 0.1873f * u - 0.4681f * v;
        rgb.b = yp + 1.8556f * u;
    } else {
        // ITU-R BT.601
        rgb.r = yp + 1.4020f * v;
        rgb.g = yp - 0.3441f * u - 0.7141f * v;
        rgb.b = yp + 1.7720f * u;
    }
    return float4(saturate(rgb), 1.0f);
}
)";

struct alignas(16) ColorParamsCB {
    uint32_t color_space = 1; // 1 = BT.709, 0 = BT.601
    uint32_t color_range = 0; // 0 = Limited, 1 = Full
    uint32_t pad[2] = {0, 0};
};

} // namespace

struct WindowsD3D11Renderer::Impl {
    bool initialized = false;
    bool device_lost = false;
    RendererInitConfig config;
    RendererTelemetry stats;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swap_chain;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> color_cb;

    // Reusable dynamic GPU texture for CPU software-decoded frames (Fix #2)
    ComPtr<ID3D11Texture2D> reusable_cpu_tex;
    uint32_t reusable_w = 0;
    uint32_t reusable_h = 0;
    DXGI_FORMAT reusable_fmt = DXGI_FORMAT_UNKNOWN;

    bool create_rtv() {
        rtv.Reset();
        if (!swap_chain || !device) return false;
        ComPtr<ID3D11Texture2D> backbuf;
        if (FAILED(swap_chain->GetBuffer(0, IID_PPV_ARGS(&backbuf))) || !backbuf) return false;
        return SUCCEEDED(device->CreateRenderTargetView(backbuf.Get(), nullptr, &rtv));
    }

    bool compile_shaders_and_states() {
        ComPtr<ID3DBlob> vs_blob, ps_blob, err_blob;
        if (FAILED(D3DCompile(kNv12ShaderHlsl, std::strlen(kNv12ShaderHlsl), nullptr, nullptr, nullptr,
                              "VSMain", "vs_4_0", 0, 0, &vs_blob, &err_blob))) {
            return false;
        }
        if (FAILED(D3DCompile(kNv12ShaderHlsl, std::strlen(kNv12ShaderHlsl), nullptr, nullptr, nullptr,
                              "PSMain", "ps_4_0", 0, 0, &ps_blob, &err_blob))) {
            return false;
        }
        if (FAILED(device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs))) {
            return false;
        }
        if (FAILED(device->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps))) {
            return false;
        }

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED(device->CreateSamplerState(&sd, &sampler))) return false;

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(ColorParamsCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        return SUCCEEDED(device->CreateBuffer(&cbd, nullptr, &color_cb));
    }

    bool upload_cpu_frame_to_texture(const DecodedVideoFrame& frame, DXGI_FORMAT fmt) {
        if (!frame.cpu_plane_buffer || frame.cpu_plane_buffer->empty()) return false;
        if (!reusable_cpu_tex || reusable_w != frame.width || reusable_h != frame.height || reusable_fmt != fmt) {
            reusable_cpu_tex.Reset();
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = frame.width;
            td.Height = frame.height;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = fmt;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DYNAMIC;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device->CreateTexture2D(&td, nullptr, &reusable_cpu_tex))) {
                return false;
            }
            reusable_w = frame.width;
            reusable_h = frame.height;
            reusable_fmt = fmt;
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(reusable_cpu_tex.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            return false;
        }
        const size_t bytes_per_pixel = (fmt == DXGI_FORMAT_P010) ? 2U : 1U;
        const size_t src_row_bytes = frame.stride_bytes > 0 ? frame.stride_bytes : (frame.width * bytes_per_pixel);
        const size_t total_rows = frame.height + (frame.height / 2U); // Y + interleaved UV
        const uint8_t* src = frame.cpu_plane_buffer->data();
        const size_t src_total = frame.cpu_plane_buffer->size();
        uint8_t* dst = static_cast<uint8_t*>(mapped.pData);

        for (size_t row = 0; row < total_rows; ++row) {
            const size_t src_off = row * src_row_bytes;
            if (src_off + src_row_bytes > src_total) break;
            std::memcpy(dst + row * mapped.RowPitch, src + src_off, std::min<size_t>(src_row_bytes, mapped.RowPitch));
        }
        context->Unmap(reusable_cpu_tex.Get(), 0);
        return true;
    }
};

WindowsD3D11Renderer::WindowsD3D11Renderer() : impl_(std::make_unique<Impl>()) {}
WindowsD3D11Renderer::~WindowsD3D11Renderer() { shutdown(); }

core::CapabilityState WindowsD3D11Renderer::capability_state() const {
    if (impl_->initialized && !impl_->device_lost) return core::CapabilityState::Verified;
    return impl_->device ? core::CapabilityState::Detected : core::CapabilityState::NotTested;
}

bool WindowsD3D11Renderer::supports_zero_copy_gpu_surfaces() const {
    return impl_->initialized && impl_->device != nullptr;
}

MediaStatus WindowsD3D11Renderer::initialize(const RendererInitConfig& config) {
    shutdown();
    impl_->config = config;

    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL actual_fl = D3D_FEATURE_LEVEL_11_0;
    const HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        levels, 4, D3D11_SDK_VERSION, &impl_->device, &actual_fl, &impl_->context
    );
    if (FAILED(hr) || !impl_->device || !impl_->context) {
        return {false, "D3D11CreateDevice failed on Windows host."};
    }

    ComPtr<ID3D10Multithread> mt;
    if (SUCCEEDED(impl_->device.As(&mt)) && mt) {
        mt->SetMultithreadProtected(TRUE);
    }

    if (!impl_->compile_shaders_and_states()) {
        shutdown();
        return {false, "Failed to compile D3D11 NV12/P010 BT.601/BT.709 shaders."};
    }

    if (config.native_window_handle != nullptr) {
        ComPtr<IDXGIDevice> dxgi_dev;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(impl_->device.As(&dxgi_dev)) ||
            FAILED(dxgi_dev->GetAdapter(&adapter)) ||
            FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
            shutdown();
            return {false, "Failed to acquire IDXGIFactory2 for swap chain creation."};
        }

        DXGI_SWAP_CHAIN_DESC1 scd = {};
        scd.Width = config.viewport_width > 0 ? config.viewport_width : 1920;
        scd.Height = config.viewport_height > 0 ? config.viewport_height : 1080;
        scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        scd.SampleDesc.Count = 1;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.BufferCount = 2;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

        const HWND hwnd = static_cast<HWND>(config.native_window_handle);
        if (FAILED(factory->CreateSwapChainForHwnd(impl_->device.Get(), hwnd, &scd, nullptr, nullptr, &impl_->swap_chain))) {
            shutdown();
            return {false, "CreateSwapChainForHwnd failed."};
        }
        if (!impl_->create_rtv()) {
            shutdown();
            return {false, "Failed to create back-buffer render target view."};
        }
    }

    impl_->device_lost = false;
    impl_->initialized = true;
    return {true, "Direct3D 11 NV12/P010 renderer initialized."};
}

MediaStatus WindowsD3D11Renderer::resize_surface(uint32_t width, uint32_t height) {
    if (!impl_->initialized) return {false, "Renderer not initialized."};
    if (width == 0 || height == 0) return {false, "Invalid zero surface dimensions."};
    impl_->config.viewport_width = width;
    impl_->config.viewport_height = height;
    if (!impl_->swap_chain) return {true, "Headless viewport dimensions updated."};

    impl_->context->OMSetRenderTargets(0, nullptr, nullptr);
    impl_->rtv.Reset();
    const HRESULT hr = impl_->swap_chain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        impl_->device_lost = true;
        return {false, "DXGI device lost during ResizeBuffers."};
    }
    if (FAILED(hr) || !impl_->create_rtv()) {
        return {false, "Swap chain ResizeBuffers or RTV recreation failed."};
    }
    return {true, {}};
}

MediaStatus WindowsD3D11Renderer::render_frame(const DecodedVideoFrame& frame) {
    if (!impl_->initialized || !impl_->device || !impl_->context) {
        return {false, "Renderer not initialized."};
    }
    if (impl_->device_lost) {
        return {false, "DXGI device lost; call handle_device_loss()."};
    }
    if (frame.width == 0 || frame.height == 0) {
        ++impl_->stats.present_errors;
        return {false, "Invalid zero-dimension frame submitted to renderer."};
    }

    // Hardening Fix #3: Validate exact pixel format (NV12 vs P010); reject unsupported formats explicitly.
    DXGI_FORMAT tex_fmt = DXGI_FORMAT_NV12;
    DXGI_FORMAT srv_y_fmt = DXGI_FORMAT_R8_UNORM;
    DXGI_FORMAT srv_uv_fmt = DXGI_FORMAT_R8G8_UNORM;
    if (frame.pixel_format == PixelFormat::P010) {
        UINT fmt_support = 0;
        if (FAILED(impl_->device->CheckFormatSupport(DXGI_FORMAT_P010, &fmt_support)) ||
            (fmt_support & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE) == 0) {
            ++impl_->stats.present_errors;
            return {false, "P010 10-bit pixel format is not supported by this D3D11 GPU/driver; negotiate NV12."};
        }
        tex_fmt = DXGI_FORMAT_P010;
        srv_y_fmt = DXGI_FORMAT_R16_UNORM;
        srv_uv_fmt = DXGI_FORMAT_R16G16_UNORM;
    } else if (frame.pixel_format != PixelFormat::NV12) {
        ++impl_->stats.present_errors;
        return {false, "Unsupported pixel format submitted to D3D11 renderer (expected NV12 or P010)."};
    }

    const auto t0 = std::chrono::steady_clock::now();

    // Hold shared_ptr alive across full draw call (Fix #1) or upload CPU-decoded planes (Fix #2).
    std::shared_ptr<void> pinned_gpu_ref = frame.gpu_surface_ref;
    ID3D11Texture2D* target_tex = nullptr;
    if (frame.is_gpu_surface && pinned_gpu_ref) {
        target_tex = static_cast<ID3D11Texture2D*>(pinned_gpu_ref.get());
    } else if (!frame.is_gpu_surface && frame.cpu_plane_buffer) {
        if (!impl_->upload_cpu_frame_to_texture(frame, tex_fmt)) {
            ++impl_->stats.present_errors;
            return {false, "Failed to upload CPU-decoded frame planes to D3D11 texture."};
        }
        target_tex = impl_->reusable_cpu_tex.Get();
    } else {
        ++impl_->stats.present_errors;
        return {false, "DecodedVideoFrame contains neither GPU surface nor CPU plane buffer."};
    }

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(impl_->context->Map(impl_->color_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        ColorParamsCB cb;
        cb.color_space = (frame.color_space == core::ColorSpace::BT709) ? 1U : 0U;
        cb.color_range = (frame.color_range == core::ColorRange::Full) ? 1U : 0U;
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        impl_->context->Unmap(impl_->color_cb.Get(), 0);
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC y_desc = {};
    y_desc.Format = srv_y_fmt;
    y_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    y_desc.Texture2D.MipLevels = 1;

    D3D11_SHADER_RESOURCE_VIEW_DESC uv_desc = {};
    uv_desc.Format = srv_uv_fmt;
    uv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    uv_desc.Texture2D.MipLevels = 1;

    ComPtr<ID3D11ShaderResourceView> srv_y, srv_uv;
    if (FAILED(impl_->device->CreateShaderResourceView(target_tex, &y_desc, &srv_y)) ||
        FAILED(impl_->device->CreateShaderResourceView(target_tex, &uv_desc, &srv_uv))) {
        ++impl_->stats.present_errors;
        return {false, "Failed to create Y/UV shader resource views for frame."};
    }

    if (impl_->rtv && impl_->swap_chain) {
        const float clear_black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        impl_->context->ClearRenderTargetView(impl_->rtv.Get(), clear_black);
        ID3D11RenderTargetView* rtvs[] = {impl_->rtv.Get()};
        impl_->context->OMSetRenderTargets(1, rtvs, nullptr);

        const auto rect = compute_aspect_fitted_viewport(
            frame.width, frame.height,
            impl_->config.viewport_width, impl_->config.viewport_height,
            impl_->config.preserve_aspect_ratio
        );
        D3D11_VIEWPORT vp = {rect.x, rect.y, rect.width, rect.height, 0.0f, 1.0f};
        impl_->context->RSSetViewports(1, &vp);

        impl_->context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        impl_->context->VSSetShader(impl_->vs.Get(), nullptr, 0);
        impl_->context->PSSetShader(impl_->ps.Get(), nullptr, 0);
        ID3D11Buffer* cbs[] = {impl_->color_cb.Get()};
        impl_->context->PSSetConstantBuffers(0, 1, cbs);
        ID3D11SamplerState* samps[] = {impl_->sampler.Get()};
        impl_->context->PSSetSamplers(0, 1, samps);
        ID3D11ShaderResourceView* srvs[] = {srv_y.Get(), srv_uv.Get()};
        impl_->context->PSSetShaderResources(0, 2, srvs);

        impl_->context->Draw(3, 0);

        const UINT sync_interval = impl_->config.vsync_enabled ? 1U : 0U;
        const HRESULT hr = impl_->swap_chain->Present(sync_interval, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            impl_->device_lost = true;
            ++impl_->stats.present_errors;
            return {false, "DXGI device lost during Present()."};
        }
    }

    ++impl_->stats.frames_presented;
    const auto t1 = std::chrono::steady_clock::now();
    impl_->stats.last_render_time_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()
    );
    return {true, {}};
}

MediaStatus WindowsD3D11Renderer::set_fullscreen(bool fullscreen) {
    if (!impl_->swap_chain) return {false, "No swap chain active for fullscreen toggle."};
    return SUCCEEDED(impl_->swap_chain->SetFullscreenState(fullscreen ? TRUE : FALSE, nullptr))
        ? MediaStatus{true, {}}
        : MediaStatus{false, "SetFullscreenState failed."};
}

MediaStatus WindowsD3D11Renderer::handle_device_loss() {
    const auto saved = impl_->config;
    shutdown();
    return initialize(saved);
}

void* WindowsD3D11Renderer::native_d3d11_device() const {
    return impl_->device.Get();
}

void WindowsD3D11Renderer::shutdown() {
    impl_->reusable_cpu_tex.Reset();
    impl_->color_cb.Reset();
    impl_->sampler.Reset();
    impl_->ps.Reset();
    impl_->vs.Reset();
    impl_->rtv.Reset();
    impl_->swap_chain.Reset();
    impl_->context.Reset();
    impl_->device.Reset();
    impl_->initialized = false;
}

RendererTelemetry WindowsD3D11Renderer::telemetry() const { return impl_->stats; }

} // namespace lightcam::media

#else

namespace lightcam::media {

struct WindowsD3D11Renderer::Impl {
    RendererTelemetry stats;
};

WindowsD3D11Renderer::WindowsD3D11Renderer() : impl_(std::make_unique<Impl>()) {}
WindowsD3D11Renderer::~WindowsD3D11Renderer() = default;

core::CapabilityState WindowsD3D11Renderer::capability_state() const { return core::CapabilityState::NotTested; }
bool WindowsD3D11Renderer::supports_zero_copy_gpu_surfaces() const { return false; }
MediaStatus WindowsD3D11Renderer::initialize(const RendererInitConfig&) {
    return {false, "NOT_TESTED: Direct3D 11 renderer is unavailable on non-Windows host."};
}
MediaStatus WindowsD3D11Renderer::resize_surface(uint32_t, uint32_t) {
    return {false, "NOT_TESTED: Direct3D 11 renderer is unavailable on non-Windows host."};
}
MediaStatus WindowsD3D11Renderer::render_frame(const DecodedVideoFrame&) {
    return {false, "NOT_TESTED: Direct3D 11 renderer is unavailable on non-Windows host."};
}
void WindowsD3D11Renderer::shutdown() {}
RendererTelemetry WindowsD3D11Renderer::telemetry() const { return impl_->stats; }
MediaStatus WindowsD3D11Renderer::set_fullscreen(bool) {
    return {false, "NOT_TESTED: Direct3D 11 renderer is unavailable on non-Windows host."};
}
MediaStatus WindowsD3D11Renderer::handle_device_loss() {
    return {false, "NOT_TESTED: Direct3D 11 renderer is unavailable on non-Windows host."};
}
void* WindowsD3D11Renderer::native_d3d11_device() const { return nullptr; }

} // namespace lightcam::media

#endif
