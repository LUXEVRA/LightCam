# LightCam Intelligent Quality Engine Specification

**Document:** `docs/QUALITY_ENGINE.md`

**Component:** `LightCam.IntelligentQualityEngine` (`src/quality_engine/`)

**Milestone:** Milestone 0 — Technical Architecture

**Status:** Draft for Review

**Date:** 6 December 2026

## 1. Mission & Core Responsibilities

`LightCam.IntelligentQualityEngine` eliminates guesswork and fake dropdown presets by matching every stream to the true end-to-end capabilities of the connected Android device, transport link, Windows PC, and output target.

Its twelve core responsibilities are:

 1. Ingest live **Windows PC capabilities** (OS, CPU, RAM, GPU, VRAM, D3D11/DXVA/MF decoders, display modes).

 2. Ingest live **Android device capabilities** (physical display, refresh rates, `MediaCodec` encoders, profiles/levels, bitrate ranges, audio support).

 3. Identify the active **transport** (USB ADB, experimental AOA, or LAN Wi-Fi).

 4. Measure **available transport bandwidth** and RTT/jitter continuously.

 5. Estimate **Android encoding load** against encoder capability ceilings and thermal/FPS feedback.

 6. Estimate **Windows decoding and rendering load** against GPU decode/3D utilization and CPU headroom.

 7. Calculate the **highest mutually supported resolution and FPS** across the entire pipeline.

 8. Select the **optimal video codec** (H.264, HEVC, or AV1) based on verified hardware acceleration on both ends.

 9. Recommend an **appropriate bitrate** based on resolution, FPS, codec, scene complexity, and bandwidth headroom.

10. **Monitor runtime performance** (delivered FPS, stage latencies, queue depths, drops, CPU/GPU/VRAM).

11. **Detect bottlenecks** precisely (Android encode, USB/Wi-Fi throughput, Windows decode, Windows render, or output target).

12. **Recommend or execute policy-compliant adjustments** with clear, human-readable explanations.

## 2. Pipeline Bottleneck Solver

The selected profile is governed by the weakest verified stage in the complete pipeline—never by GPU model alone:

$$
\text{Effective Profile} = \min(\text{Android Capture},\ \text{Android Encode},\ \text{Transport Throughput},\ \text{Windows Decode},\ \text{Windows Render},\ \text{Output Target})
$$

### 2.1 Capability Validation Rules

1. **Resolution Integrity Check:** Compare candidate resolution against `android.physical_display_res`.

   * If `candidate <= physical_display_res`: tag as `Native` (if exact match) or `Downscaled`.

   * If `candidate > physical_display_res`: allow only if encoder and decoder support it, and tag explicitly as `Upscaled (Non-Native Detail)`.

2. **Codec Intersection Check:** Build the intersection of `(Android HW Encoders)` $\cap$ `(Windows HW Decoders)`.

   * Prefer **HEVC** over **H.264** for 1440p/4K when both ends verify HW support and low latency.

   * Prefer **AV1** only when both ends verify HW support and latency benchmarks pass.

   * Fall back to **H.264** (or tested Windows SW decode) when HEVC/AV1 HW decode is absent (e.g., legacy GPUs such as the GT 710).

3. **Output Target Awareness:** Consider both the local monitor resolution/refresh rate and active OBS/recording target so the engine does not waste bandwidth or decode capacity unnecessarily unless requested (e.g., `ULTRA QUALITY` or recording at higher resolution).

## 3. Automatic Optimization Modes

| Mode | Resolution & FPS Priority | Bitrate & Codec Behavior | Queue & Latency Policy | User Override Rule | 
| ----- | ----- | ----- | ----- | ----- | 
| **A. AUTO QUALITY** | Highest practical mutually supported resolution and FPS without unnecessary downscaling | High-quality encoding; prefers verified HW HEVC/AV1, else high-bitrate H.264 | Moderate bounded queue (2–3 frames) for smooth quality without stutter | Explains any hardware/transport limitation transparently | 
| **B. AUTO PERFORMANCE** | Balances resolution and FPS for sustained smooth playback | Suitable bitrate with generous headroom; avoids excessive CPU/GPU saturation | Balanced queue depth; prioritizes consistent frame pacing | Explains when resolution/bitrate is tuned for stability | 
| **C. ULTRA QUALITY** | Maximum verified resolution (up to 4K60 / Native) and frame rate | High-bitrate or visually lossless mode when hardware & bandwidth permit; prefers HW acceleration | Quality-preserving queue depth | Flags any upscaled mode clearly; warns if hardware load approaches ceiling | 
| **D. LOW LATENCY** | Selects fastest verified hardware encode/decode path | Low-latency codec flags (`KEY_LOW_LATENCY`); tuned bitrate to prevent transport queueing | Minimal queue depth (1–2 frames); prefers newest frame, reports `stale_discarded` separately | Prioritizes glass-to-glass responsiveness over buffering | 
| **E. CUSTOM** | 100% manual control of resolution, FPS, codec, bitrate, and advanced flags | Strictly obeys user values within hard codec safety bounds | User-selectable queue/latency policy | **Never changes manual settings without explicit user permission** | 

### 3.1 Transparent Decision Explanations

Every automatic recommendation generates a structured rationale surfaced in the UI and diagnostics log. Example outputs:

* *"Selected 1080p60 H.264 (25 Mbps) via USB: Phone display is 1080p native; Windows GPU verified H.264 hardware decode only (no HEVC/AV1 hardware decoder detected)."*

* *"4K60 profile marked Upscaled: Connected phone physical display is 1080p; selecting 3840 × 2160 will upscale 1080p capture without adding native 4K detail."*

* *"Bitrate reduced from 35 Mbps to 22 Mbps (Balanced Policy): Wi-Fi throughput dropped to 26 Mbps; resolution and FPS preserved."*

## 4. Runtime Adaptive Bitrate (ABR) & Quality Policies

When live telemetry detects rising transport RTT, send-queue growth, or throughput drop:

1. **Measure** actual link throughput, RTT, and packet loss over a rolling window (2–3 seconds).

2. **Isolate** whether the bottleneck is transport bandwidth versus Android encode or Windows decode/render overload.

3. **Adjust** only according to the active user policy, using hysteresis (cooldown timers) to prevent rapid oscillation.

4. **Verify** whether queue depth, latency, and drop rate improved after the adjustment.

5. **Notify** the user in the UI with what changed and why.

| Policy | Bitrate Adjustment | Resolution / FPS Changes | User Notification | 
| ----- | ----- | ----- | ----- | 
| **Quality First** | Reduces bitrate gradually down to configured quality floor | **Never** automatically reduces resolution or FPS | Notifies on bitrate floor hit or link congestion | 
| **Balanced** | Adjusts bitrate first within configured limits | Steps down FPS or resolution only after sustained congestion below bitrate floor; restores when link recovers | Displays active reduction and exact cause | 
| **Smoothness First** | Aggressively trims bitrate to protect frame pacing and latency | Steps down resolution/FPS earlier when needed to keep playback smooth | Displays active reduction and exact cause | 
| **Manual** | **Disabled** (zero automatic changes) | **Disabled** (zero automatic changes) | Displays non-intrusive bottleneck warnings only | 

## 5. Performance Dashboard Data Contract

`LightCam.IntelligentQualityEngine` and `LightCam.Diagnostics` feed the live Performance Dashboard at 1 Hz (with ring-buffered rolling history), strictly separating requested settings from actual measurements:

* **Video Geometry:** Physical Source Resolution, Requested Resolution, Actual Output Resolution (with `Native` / `Downscaled` / `Upscaled` badge).

* **Frame Rate & Pacing:** Target FPS, Actual Delivered FPS (capture / decode / render), 1% Low FPS, frame-time jitter.

* **Codec & Bitrate:** Active Codec, Active Encoder (Android), Active Decoder (Windows HW vs. SW), Target Bitrate vs. Actual Bitrate.

* **Latency & Drops:** Encode, Transport, Decode, Render, and Total Measured Latency; separate counters for `stale_discarded` vs. `error_dropped` per stage.

* **System & Link:** CPU%, GPU% (3D & Video Decode where available), RAM/VRAM usage, USB/Wi-Fi link status & throughput, Active Optimization Mode & ABR Policy.

## 6. Milestone 2 Unit Verification Plan

Before wiring live streams, `LightCam.IntelligentQualityEngine` will be unit-tested against deterministic hardware fixtures:

* Dev PC fixture (`GT 710` H.264-only HW decode + `i3-9100F` + 1080p phone) verifying honest upscaling badges and H.264 selection.

* Mid-range and high-end fixtures (HEVC/AV1 HW decode + 1440p/4K phones) verifying 1440p60 and 4K60 unlocking with zero artificial caps.

* `CUSTOM` mode immutability test ensuring zero unauthorized setting changes under simulated congestion.

* ABR policy state-machine tests (`Quality First`, `Balanced`, `Smoothness First`, `Manual`) verifying hysteresis and notification emission.
## 7. Milestone 2 Implementation & Verification Status

- **Implemented Modules (Portable Standard C++20):**
  - `src/core/`: `capability_state.hpp`, `quality_profile.hpp/.cpp`, `hardware_capabilities.hpp`, `session_state.hpp/.cpp`, `telemetry.hpp/.cpp`.
  - `src/quality_engine/`: `quality_classifier.hpp/.cpp`, `diagnostics_importer.hpp/.cpp`, `quality_engine.hpp/.cpp`, `abr_controller.hpp/.cpp`.
  - `tests/quality_engine/test_core_and_quality_engine.cpp`: 9 unit test suites covering all 6 profiles, capability intersection, unsupported codecs, `NOT TESTED` handling, all 5 optimization modes, `CUSTOM` immutability, all 4 ABR policies with hysteresis, upscaling honesty, telemetry separation, and `hardware_report.json` import.
- **Verification Environment:** Compiled with `g++ 12.2.0 -std=c++20 -Wall -Wextra -Werror -Wpedantic -O2` on Linux x86_64; all 9 simulated-fixture unit test suites passed.
- **Unverified Scope:** MSVC x64 Windows build and live hardware execution remain `NOT TESTED` in this cloud Linux environment.
