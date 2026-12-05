# LightCam GPU Memory & Resource Ownership Architecture

**Document:** `docs/GPU_MEMORY_ARCHITECTURE.md`  
**Date:** 6 December 2026

## 1. Zero-Unnecessary-Copy Pipeline

1. **Compressed Stream:** Encoded LCMP v1 payloads live in immutable `SharedImmutableBuffer` (`std::shared_ptr<const std::vector<uint8_t>>`) shared zero-copy between `PreviewFrameQueue` and `RecordingPacketQueue`.
2. **Shared D3D11 Device:** `WindowsD3D11Renderer` owns the multithread-protected `ID3D11Device` (`ID3D10Multithread::SetMultithreadProtected(TRUE)`) and passes it into `WindowsMfD3D11Decoder` via `IMFDXGIDeviceManager`.
3. **GPU-Resident NV12 Surfaces:** Hardware MFT output samples remain on the GPU as `ID3D11Texture2D` NV12 surfaces (`DecodedVideoFrame::is_gpu_surface = true`), bound directly to Y/UV `ID3D11ShaderResourceView` slots in the D3D11 pixel shader.
4. **Bounded Buffers:** `WindowsMfD3D11Decoder` caps its internal decoded output queue (`kMaxDecodedQueue = 4`) so VRAM usage remains strictly bounded even on 2 GB VRAM cards like the NVIDIA GT 710.
5. **Device Loss Cleanup:** Both `WindowsMfD3D11Decoder::recover_from_device_loss()` and `WindowsD3D11Renderer::handle_device_loss()` release all COM resources deterministically before recreating the device and swap chain.
