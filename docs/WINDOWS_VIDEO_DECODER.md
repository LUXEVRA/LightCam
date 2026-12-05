# LightCam Windows Video Decoder Architecture

**Document:** `docs/WINDOWS_VIDEO_DECODER.md`  
**Implementation:** `src/media/decoder/win_mf_d3d11_decoder.hpp`, `src/media/decoder/win_mf_d3d11_decoder.cpp`  
**Date:** 6 December 2026

## 1. Design Overview

`WindowsMfD3D11Decoder` implements `IVideoDecoder` using **Windows Media Foundation (`IMFTransform`)** coupled with **Direct3D 11 (`ID3D11VideoDevice`, `IMFDXGIDeviceManager`)**:
- **Live capability verification:** Queries `ID3D11VideoDevice::GetVideoDecoderProfileCount`, `GetVideoDecoderProfile`, and `GetVideoDecoderConfigCount` at the requested resolution and `DXGI_FORMAT_NV12` before activating a hardware MFT—never assuming support from GPU brand names.
- **Hardware-first with software fallback:** Attempts `MFT_ENUM_FLAG_HARDWARE` bound to the shared D3D11 device (`MFT_MESSAGE_SET_D3D_MANAGER`) and enables `CODECAPI_AVLowLatencyMode` when requested. If hardware decode is unavailable (e.g., HEVC/AV1 on legacy GPUs like the GT 710), falls back cleanly to software MFT (`software_fallback_active = true`).
- **Stream robustness:** Handles `MF_E_TRANSFORM_STREAM_CHANGE` (resolution/format renegotiation), `MFSampleExtension_CleanPoint` (keyframes), microsecond-to-100ns timestamp preservation, portrait/landscape metadata, and `DXGI_ERROR_DEVICE_REMOVED` / `DXGI_ERROR_DEVICE_RESET` via `recover_from_device_loss()`.
- **Licensing:** Uses inbox Windows Media Foundation & Direct3D 11 APIs (zero GPL/nonfree FFmpeg dependency required for hardware decoding). Any future optional FFmpeg decoder fallback must use dynamically linked **LGPL v2.1+** binaries without `--enable-gpl` or `--enable-nonfree`.

## 2. Verification Status
- **Linux Sandbox:** Compiles cleanly under `#ifndef _WIN32` and honestly reports `CapabilityState::NotTested`.
- **Windows MSVC x64 / Live GPU Execution:** Ready for GitHub Actions `windows-latest` CI and Windows 10/11 hardware; live GPU decoding remains **`NOT TESTED`** in this cloud Linux environment.
