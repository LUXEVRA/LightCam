# LightCam Performance Benchmarking & Test Strategy

**Document:** `docs/PERFORMANCE_BENCHMARKS.md`  
**Milestone:** Milestone 0 — Architecture & Test Plan  
**Status:** Test Plan Ready; All Hardware Runs `NOT TESTED`  
**Date:** 6 December 2026

## 1. Measurement Integrity Rules

1. **Zero simulated passes:** Never report a profile (especially 1440p60 or 4K60) as passing based on synthetic estimates or theoretical hardware specs.
2. **Explicit `NOT TESTED` marking:** Whenever compatible hardware is unavailable for a given profile or codec, record the test row as **`NOT TESTED`** with the reason (e.g., `No 4K60-capable Android encoder available`).
3. **Requested vs. Actual separation:** Every benchmark report must record requested resolution, source physical resolution, actual encoded resolution, target FPS, and actual delivered FPS independently.
4. **Separate drop accounting:** Deliberate stale-frame discards (used in `LOW LATENCY` mode to cap latency) must be counted and reported separately from unintended pipeline drops (capture, encode, transport, decode, or render failures).

## 2. Core Profile Benchmark Matrix

All six core profiles plus Native and Custom modes must be tested independently over **USB** and **Wi-Fi** on each hardware tier.

### 2.1 Development Test Rig (`i3-9100F` / `GT 710 2 GB` / `Samsung M17 5G`)

| Profile | Transport | Codec / Decoder Path | Delivered FPS (Avg / 1% Low) | Stale Discards / Error Drops | Latency (Median / p95 ms) | CPU / GPU / RAM | Status |
|---|---|---|---|---|---|---|---|
| 1920 × 1080 @ 30 FPS | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| 1920 × 1080 @ 60 FPS | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| 2560 × 1440 @ 30 FPS (QHD) | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| 2560 × 1440 @ 60 FPS (QHD) | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| 3840 × 2160 @ 30 FPS (4K UHD) | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| 3840 × 2160 @ 60 FPS (4K UHD) | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| Native Device Resolution / FPS | USB (ADB) | Pending probe | — | — | — | — | **NOT TESTED** |
| 1920 × 1080 @ 30 / 60 FPS | Wi-Fi (LAN) | Pending probe | — | — | — | — | **NOT TESTED** |
| 2560 × 1440 @ 30 / 60 FPS (QHD) | Wi-Fi (LAN) | Pending probe | — | — | — | — | **NOT TESTED** |
| 3840 × 2160 @ 30 / 60 FPS (4K UHD) | Wi-Fi (LAN) | Pending probe | — | — | — | — | **NOT TESTED** |

### 2.2 Multi-Class PC & Android Expansion Matrix

Before claiming broad 1440p60 / 4K60 compatibility, the identical matrix must be executed on:

- **PC Tier B (Mid-Range):** Modern 6–8 core CPU + HW HEVC/AV1 GPU (e.g., RTX 3050 / RX 6600 / Intel Iris Xe) — **NOT TESTED**.
- **PC Tier C (High-End Creator):** 8+ core CPU + RTX 4060+ / RX 7600+ on Windows 11 — **NOT TESTED**.
- **Android Tier B & C:** At least one Google Pixel device and one flagship Snapdragon/Dimensity device with native QHD/high-refresh display and 4K60 `MediaCodec` encoder — **NOT TESTED**.

## 3. Required Metrics & Measurement Methods

| Category | Metrics Collected | Measurement Method |
|---|---|---|
| **Frame Delivery** | `frames_captured`, `frames_encoded`, `frames_transmitted`, `frames_decoded`, `frames_rendered`, `stale_discarded`, `error_dropped` | Atomic per-stage counters in `LightCam.Diagnostics` sampled every 1 second |
| **Frame Pacing** | Average FPS, minimum FPS (1% low), inter-frame presentation interval (p50, p95, p99 ms) | High-resolution QPC (`QueryPerformanceCounter`) timestamps at D3D11 `Present()` |
| **Latency** | Encode, transport, decode, render, and total end-to-end latency | Stage-to-stage monotonic timestamps + external high-speed camera / LED / millisecond-clock glass-to-glass test ($\ge 100$ samples) |
| **Visual Quality** | Blocking, banding, sharpness, BT.601/BT.709 color fidelity, aspect ratio | Controlled test patterns (gradient ramps, moving fine text, 60 FPS motion grid) + SSIM / PSNR comparison against source PNGs |
| **System Resources** | Process CPU%, total CPU%, GPU 3D%, GPU Video Decode%, VRAM, RAM working set | Windows PDH / DXGI memory queries / DXCore or Task Manager counters |
| **Audio Sync** | Audio-to-video offset (ms) and drift over 30 minutes | Flash + beep clapper clip recorded externally and via internal mux timestamps |
| **Recording Overhead** | Live preview FPS & latency delta with MP4/MKV passthrough recording ON vs. OFF | Side-by-side 10-minute run comparing live preview metrics |
| **Stability** | Crash count, memory growth (MB/hr), reconnect time (s) | 30-minute continuous soak test + induced cable unplug & Wi-Fi drop tests |

## 4. Standardized Test Scenarios

1. **Steady-State Quality Run (10 min per profile):** High-motion gameplay or 60 FPS video playback; record full telemetry CSV/JSON.
2. **Hardware vs. Software Decode A/B Benchmark:** Compare D3D11VA/DXVA hardware decode against FFmpeg software decode on the same recorded bitstream to verify whether hardware decode is genuinely faster and more stable on the target GPU.
3. **Wi-Fi Bandwidth Degradation Test:** Throttle LAN throughput step-by-step (e.g., 50 Mbps → 20 Mbps → 8 Mbps → 50 Mbps) and verify all four ABR policies (`Quality First`, `Balanced`, `Smoothness First`, `Manual`) behave strictly per specification.
4. **Orientation & Resolution Change Stress:** Rotate the phone repeatedly between portrait and landscape while streaming and recording; verify zero crashes, zero orphan processes, and accurate aspect ratio.
5. **OBS + Passthrough Recording Concurrency:** Run OBS Window Capture alongside local MP4/MKV stream-copy recording and verify live preview frame pacing does not degrade unexpectedly.
6. **Failure Recovery Suite:** Unplug USB cable mid-stream, lock/unlock phone, revoke ADB authorization, trigger phone battery saver/thermal throttling, and remove Windows audio output device.

## 5. Benchmark Output Format (`LightCam.Benchmarking`)

Each automated test run outputs a machine-readable JSON summary and per-second CSV trace stored locally (with device serials redacted on export):

- `run_metadata`: timestamp, LightCam version, OS build, CPU, GPU, GPU driver, Android model, Android API, transport type.
- `requested_profile`: resolution, FPS, codec, bitrate, optimization mode, ABR policy, upscaling flag.
- `actual_summary`: delivered FPS (avg/min/p95), stage drop counts, stale discard count, latency breakdown (median/p95), CPU/GPU/RAM peaks, A/V sync offset, pass/fail/not-tested verdict.

## 6. Milestone 2 Unit Test vs. Real Hardware Separation

- **Unit Tests Passed (Simulated Fixtures Only):** Frame telemetry math (average FPS, 1% low FPS, frame-time jitter, latency breakdown, and strict separation of `stale_frames_discarded` vs. `processing_drops`) and ABR policy transitions passed in `tests/quality_engine/test_core_and_quality_engine.cpp`.
- **Real Hardware Benchmarks:** **ALL 6 PROFILES REMAIN `NOT TESTED`**. Simulated unit-test fixtures are never counted as real hardware benchmark passes.
