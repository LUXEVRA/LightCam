# LightCam Video Quality Specification

**Document:** `docs/VIDEO_QUALITY_SPEC.md`  
**Milestone:** Milestone 0 — Architecture & Specification  
**Status:** Draft for Review  
**Date:** 6 December 2026  
**Related PRD:** `LightCam_Technical_PRD.md` (preserved intact; this specification supersedes the PRD's initial 1080p Free Core cap and P2 resolution gating)

## 1. Core Video Quality Principles

LightCam is engineered to deliver the highest practical real-world visual quality supported by each user's actual Android phone, transport link, and Windows PC.

1. **No artificial 1080p ceiling:** Resolution and frame rate are never paywalled or capped to Full HD. Free Core users receive full access to every resolution and FPS profile their hardware can genuinely sustain. Paid Advanced features are restricted to creator workflow capabilities (multi-device management, virtual camera output, multi-track audio/recording, local automation API, and advanced overlays).
2. **Hardware-validated profiles only:** Selectable quality profiles are never static fake dropdowns. Every profile is validated end-to-end against live Android capture/encode capabilities, transport throughput, Windows decode/render capabilities, and output target limits.
3. **Truth in labeling:** LightCam strictly distinguishes requested settings from actual delivered performance, native capture detail from upscaled output, and visually lossless compression from mathematically lossless encoding.
4. **Future-proof scalability:** Capabilities are never hardcoded to the development test rig (`Intel Core i3-9100F`, `NVIDIA GT 710 2 GB`). High-end PCs and flagship Android devices automatically unlock 1440p60, 4K60, high-refresh native modes, HEVC, and AV1 when verified.

## 2. Supported Resolution and Frame Rate Profiles

### 2.1 Core Selectable Profiles

| Profile ID | Standard Label | Resolution | Frame Rate | Aspect Ratio (Landscape) | Terminology Clarification |
|---|---|---|---|---|---|
| `P1_1080P30` | Full HD 1080p30 | 1920 × 1080 | 30 FPS | 16:9 | Standard Full HD |
| `P2_1080P60` | Full HD 1080p60 | 1920 × 1080 | 60 FPS | 16:9 | High-motion Full HD |
| `P3_1440P30` | QHD / 1440p30 (Consumer 2K) | 2560 × 1440 | 30 FPS | 16:9 | Consumer QHD 2K; distinct from DCI 2K (2048 × 1080) |
| `P4_1440P60` | QHD / 1440p60 (Consumer 2K) | 2560 × 1440 | 60 FPS | 16:9 | Consumer QHD 2K; distinct from DCI 2K (2048 × 1080) |
| `P5_2160P30` | 4K UHD 2160p30 | 3840 × 2160 | 30 FPS | 16:9 | Consumer 4K UHD; distinct from DCI 4K (4096 × 2160) |
| `P6_2160P60` | 4K UHD 2160p60 | 3840 × 2160 | 60 FPS | 16:9 | Consumer 4K UHD; distinct from DCI 4K (4096 × 2160) |

### 2.2 Extended & Dynamic Modes

In addition to the six core profiles, the video engine supports:

- **Native Device Resolution:** Captures at the phone's exact physical display dimensions (e.g., `2400 × 1080` or `3120 × 1440`) with zero aspect-ratio cropping or scaling distortion.
- **Native Device Frame Rate:** Supports 90 FPS or 120 FPS where the Android display mode, `MediaCodec` encoder, transport bandwidth, and Windows decoder/display all pass capability validation.
- **Custom Resolution & Custom FPS:** Manual width, height (aligned to codec macroblock/CTU requirements, typically 16-pixel alignment), and target frame rate in `CUSTOM` mode.
- **Portrait and Landscape Orientation:** Dynamic rotation handling without tearing down the session; portrait dimensions invert width and height (e.g., `1080 × 1920`, `1440 × 2560`, `2160 × 3840`).
- **Automatic Resolution Selection:** Managed by `LightCam.IntelligentQualityEngine` based on end-to-end hardware and transport telemetry.

## 3. End-to-End Validation & Upscaling Honesty

Every profile presented in the UI carries an explicit validation tag computed from live hardware probes:

| Validation Tag | Condition | UI Presentation Rule |
|---|---|---|
| **Native** | `encoded_res == physical_display_res` and all pipeline stages pass | Shown as optimal native match. |
| **Downscaled** | `encoded_res < physical_display_res` and all pipeline stages pass | Shows exact source-to-output scale ratio (e.g., `2400×1080 → 1920×1080`). |
| **Upscaled (Non-Native Detail)** | `encoded_res > physical_display_res` (e.g., 1080p phone outputting 3840 × 2160) | Explicitly labeled **Upscaled** with a tooltip stating that upscaling does not add genuine native 4K pixel detail. Never marketed as native 4K capture. |
| **Unsupported** | Any stage (Android encoder, Windows decoder, driver, or VRAM) fails probe | Disabled or flagged with the exact limiting stage and human-readable reason. |

## 4. Image Quality & Color-Space Requirements

To maximize perceptual fidelity and avoid generational degradation:

1. **Zero unnecessary scaling:** Prefer 1:1 capture-to-encode dimensions and let the Windows D3D11 renderer handle final viewport presentation scaling in a single high-quality shader pass.
2. **Zero repeated color-space conversions:** Capture directly into a `MediaCodec` hardware `Surface` (`COLOR_FormatSurface`) on Android and decode directly to GPU NV12 textures (`ID3D11Texture2D`) on Windows, performing one YUV-to-RGB conversion on the GPU at render time.
3. **Accurate BT.601 and BT.709 handling:** Propagate color standard (`BT.601` for SD/legacy paths, `BT.709` for HD/QHD/4K), transfer characteristics, and color range (limited vs. full) from the Android encoder through stream metadata into the Windows D3D11 pixel shader.
4. **Aspect ratio & chroma preservation:** Preserve exact source aspect ratio with letterbox/pillarbox options; avoid unnecessary 4:2:0 ↔ 4:4:4 round-trips.
5. **No unrequested post-processing:** Disable artificial sharpening, aggressive denoising, and synthetic frame interpolation unless explicitly enabled by the user.
6. **Zero unnecessary recompression:** Local MP4/MKV recording must mux the original encoded bitstream directly when container and codec are compatible.

## 5. Compression Tiers & Bitrate Guidelines

LightCam targets maximum perceptual quality rather than aggressive bandwidth reduction. Recommended bitrates scale with resolution, frame rate, codec efficiency, scene complexity, and measured transport capacity.

### 5.1 Supported Compression Modes

- **High-Quality H.264 (AVC):** Universal baseline; High Profile where supported; preferred when HEVC/AV1 hardware acceleration is absent on either endpoint.
- **High-Quality H.265 (HEVC):** Main / Main10 Profile when both Android hardware encoder and Windows hardware decoder verify support; delivers superior detail retention at equal bitrate.
- **AV1:** Enabled only when verified hardware encoding and decoding exist on both endpoints and latency meets real-time thresholds.
- **High-Bitrate Mode:** Raises target bitrate ceilings (especially over USB) to minimize macroblocking, banding, and fine-text blur in fast gaming motion.
- **Visually Lossless Mode:** Very high bitrate / low-QP hardware encoding where hardware encoder limits and transport bandwidth permit. Explicitly labeled **Visually Lossless (Lossy Compression)**.
- **Experimental Lossless Mode:** True mathematically lossless coding (e.g., lossless H.264/HEVC profiles where explicitly supported by codec and decoder). Never applied to ordinary lossy hardware encoders.
- **Uncompressed Mode (Experimental):** Raw frame transmission only when hardware capture, USB 3.x/high-bandwidth transport, and Windows memory bandwidth can sustain it without pipeline stalls.

### 5.2 Baseline Bitrate Recommendation Matrix (Starting Targets)

These values are baseline starting points for `LightCam.IntelligentQualityEngine`; actual runtime bitrates adapt to measured transport headroom and manual user overrides.

| Profile | H.264 Baseline (Mbps) | H.264 High-Quality (Mbps) | HEVC / AV1 Baseline (Mbps) | HEVC / AV1 High-Quality (Mbps) |
|---|---|---|---|---|
| 1080p30 | 8 – 12 | 16 – 25 | 6 – 9 | 12 – 18 |
| 1080p60 | 14 – 20 | 25 – 40 | 10 – 15 | 18 – 30 |
| 1440p30 (QHD) | 16 – 22 | 28 – 45 | 12 – 18 | 22 – 35 |
| 1440p60 (QHD) | 24 – 35 | 45 – 65 | 18 – 26 | 35 – 50 |
| 2160p30 (4K UHD) | 28 – 40 | 50 – 80 | 20 – 30 | 40 – 65 |
| 2160p60 (4K UHD) | 45 – 65 | 80 – 120 | 35 – 50 | 60 – 95 |

Users may override bitrate manually in `CUSTOM` mode within verified encoder/transport safety bounds.

## 6. Transparent Reporting Contract

LightCam's UI, logs, and diagnostics must always separate **Requested** from **Actual** values:

- Requested Resolution vs. Physical Source Resolution vs. Actual Encoded/Output Resolution.
- Target FPS vs. Actual Delivered FPS (capture, decode, and render rates).
- Requested Codec/HW Acceleration vs. Active Encoder/Decoder backend.
- Target Bitrate vs. Measured Real-Time Bitrate.
- Deliberate Stale-Frame Discards vs. Unintended Pipeline Frame Drops.
