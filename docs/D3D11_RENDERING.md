# LightCam Direct3D 11 Renderer Specification

**Document:** `docs/D3D11_RENDERING.md`  
**Implementation:** `src/media/renderer/win_d3d11_renderer.hpp`, `src/media/renderer/win_d3d11_renderer.cpp`  
**Date:** 6 December 2026

## 1. Zero-Copy NV12 Shader Pipeline

`WindowsD3D11Renderer` implements `IVideoRenderer`:
- Creates a multithread-protected `ID3D11Device` (`D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT`) exposed via `native_d3d11_device()` so `WindowsMfD3D11Decoder` decodes directly onto the exact same GPU device.
- Binds decoded `ID3D11Texture2D` NV12 surfaces directly as `DXGI_FORMAT_R8_UNORM` (Y plane) and `DXGI_FORMAT_R8G8_UNORM` (UV plane) shader resource views—eliminating GPU-to-CPU-to-GPU readbacks.
- Executes a single-pass fullscreen-triangle HLSL pixel shader (`vs_4_0` / `ps_4_0`) selecting exact **ITU-R BT.601** or **ITU-R BT.709** color-conversion coefficients per frame via a dynamic constant buffer (`ColorParamsCB`).
- Uses `DXGI_SWAP_EFFECT_FLIP_DISCARD` with configurable VSync (`sync_interval = 0` for low latency, `1` for tear-free VSync), dynamic `resize_surface()`, `set_fullscreen()`, portrait/landscape aspect-ratio fitting (`compute_aspect_fitted_viewport()`), and `handle_device_loss()` full resource recreation.
- Exposes `IRenderSurfaceHost` for clean future Qt 6 `QWidget::winId()` (`HWND`) embedding.

## 2. Verification Status
- Portable aspect-ratio viewport math (`1080p`, `1440p`, `4K`, portrait/landscape): **VERIFIED** in unit tests.
- Live Windows D3D11 swap-chain presentation: **`NOT TESTED`** in this cloud Linux environment (tested via `test_windows_d3d11_mf` on Windows CI/PC).
