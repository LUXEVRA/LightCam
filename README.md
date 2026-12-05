# LightCam — High-Quality Hardware-Aware Android-to-Windows Screen Mirroring

**Current Status:** `1.0.0-rc2` (Release Candidate — Cloud C++20 & Native MKV Verified; Pending GitHub Actions Windows/Android CI & Physical Hardware E2E Testing)

LightCam is a modular, local-first Android-to-Windows screen mirroring, recording, and creator platform supporting **1080p30/60**, **1440p30/60 (QHD / Consumer 2K)**, **4K30/60 (UHD)**, **Native**, and **Custom** profiles validated against real hardware capabilities—with zero artificial 1080p ceilings and zero resolution paywalls.

## Repository Structure

- `src/core/` — `LightCam::Core` (quality profiles, capability states, session state machine, telemetry)
- `src/quality_engine/` — `LightCam::IntelligentQualityEngine` (5 optimization modes, 4 ABR policies, runtime pipeline bridge)
- `src/media/` — `LightCam::MediaPipeline` (LCMP v1 & v1.1 `StreamConfig`, lock-free SPSC queues, Windows Media Foundation + D3D11 decoder, D3D11 NV12/P010 renderer, WASAPI audio)
- `src/transport/` — `LightCam::Transport` (Win32/WinSock ADB bridge, wireless TLS state machine, OOB SHA-256 pairing, LAN discovery, `NetworkQualityEstimator`)
- `src/recording/` — `LightCam::Recording` (native Matroska `.mkv` passthrough muxer with Annex-B → AVCC conversion, integrity monitor, drain barrier)
- `src/obs/` — `LightCam::OBS` (OBS Window Capture workflow, Win11 Virtual Camera probe, BMP screenshots)
- `src/desktop/` — `LightCamAppController` + Modern Dark Qt 6 Desktop GUI (all 11 sections)
- `android/LightCamSender/` — Independent Kotlin Android companion (`MediaProjection`, `VirtualDisplay`, `MediaCodec` Surface encoder, `AndroidAudioCapture`, LCMP v1/v1.1)
- `tools/LightCam.Diagnostics/` — Standalone read-only Windows/Android hardware probe
- `docs/` — Complete technical specifications, architecture docs, user guide, and troubleshooting

## License & Third-Party Compliance

See `THIRD_PARTY_NOTICES.md` for full Qt 6 (LGPLv3), FFmpeg (LGPL v2.1+), OBS Studio (GPLv2 isolation), and Android/Kotlin (Apache-2.0) compliance rules.
