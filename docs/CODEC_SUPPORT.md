# LightCam Codec Support Matrix

**Document:** `docs/CODEC_SUPPORT.md`  
**Date:** 6 December 2026

| Codec | Windows MF Subtype | D3D11 Video Profile GUID | Hardware Support Policy | Status in Cloud Linux Sandbox |
|---|---|---|---|---|
| **H.264 (AVC)** | `MFVideoFormat_H264` | `D3D11_DECODER_PROFILE_H264_VLD_NOFGT` | Primary universal baseline; queried live via `GetVideoDecoderConfigCount` | Windows code implemented; live GPU **`NOT TESTED`** |
| **H.265 (HEVC)** | `MFVideoFormat_HEVC` | `D3D11_DECODER_PROFILE_HEVC_VLD_MAIN` | Enabled when driver verifies NV12/P010 decode configs; software fallback otherwise | Windows code implemented; live GPU **`NOT TESTED`** |
| **AV1** | `MFVideoFormat_AV1` (`AV01`) | `D3D11_DECODER_PROFILE_AV1_VLD_PROFILE0` | Enabled only when hardware decode profile & configs are verified | Windows code implemented; live GPU **`NOT TESTED`** |

## Licensing Compliance
- Windows Media Foundation and Direct3D 11 are inbox OS APIs with zero third-party GPL obligations.
- Optional future FFmpeg software/hardware fallback must strictly use dynamically linked **LGPL v2.1+** builds (compiled without `--enable-gpl` and `--enable-nonfree`).
