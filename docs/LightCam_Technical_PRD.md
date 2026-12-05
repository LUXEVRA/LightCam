# LightCam — Technical Product Requirements Document (PRD)

**Working product name:** LightCam  
**Product type:** Android-to-Windows screen mirroring, device control, audio, recording and creator platform  
**Business model:** Free Core + optional paid Advanced features  
**Initial platforms:** Android sender / Windows 10 and Windows 11 desktop receiver  
**Document status:** Draft for implementation planning  
**Prepared:** 6 December 2026

---

## 1. Executive summary

LightCam is an all-purpose phone-to-PC platform. Its first job is dependable, low-latency Android screen mirroring on Windows. It will grow into a creator tool for gaming, OBS workflows, recording, audio routing, device control, multi-device monitoring and automation.

LightCam will not attempt to reproduce DouWan's proprietary source code, protocol, branding or assets. The DouWan installation investigation supplied by the user is treated as **technical evidence to validate**, not as a complete or independently verified description of DouWan's internal implementation. Findings such as QtScrcpy-related class names, FFmpeg imports, OBS-derived components, AOA/WinUSB strings and rendering symbols are useful research leads. Runtime testing must confirm which path is actually used in each connection mode.

The product will use a staged implementation strategy:

1. Establish a working USB mirroring baseline using the official scrcpy project as an initial engine/reference.
2. Build LightCam's own Windows desktop experience, device/session management, settings and diagnostics.
3. Add a proper in-app media pipeline and creator features after the baseline has been measured.
4. Develop an independent Android companion sender using official Android APIs.
5. Prototype AOA-based USB operation as an optional, device-dependent alternative to ADB.
6. Add secure direct Wi-Fi streaming and advanced creator features.

The product must not claim zero latency or zero frame drops. It must measure latency, frame delivery, audio sync, resource usage and connection stability, then improve those measurements.

## 2. Product vision and positioning

**Vision:** Make phone-to-PC connection and content capture straightforward for everyday users, gamers and creators, while keeping the essential product useful without a subscription.

**Positioning:** A local-first, creator-friendly Android-to-Windows platform that combines mirroring, control, recording and OBS workflows in one coherent desktop application.

### 2.1 Product principles

- **Reliable before flashy:** connection stability and frame delivery take priority over UI animation.
- **Low latency by measurement:** minimize buffering and avoid unnecessary copies, but expose real measured performance rather than promising zero delay.
- **Hardware-aware:** detect the phone encoder, PC decoder, graphics driver and display capabilities; provide safe fallbacks.
- **Local-first:** basic mirroring must not require an account, cloud service or internet connection.
- **Permission-respecting:** screen capture, audio capture, device authorization and driver installation must use supported operating-system flows.
- **Transparent:** show whether a connection uses ADB, AOA, Wi-Fi or another supported transport.
- **Free Core remains useful:** no watermark, advertisements or artificial degradation of basic mirroring.
- **Modular and testable:** transport, capture, codec, renderer, audio, recording and UI are separate modules.
- **License-aware:** maintain a component inventory and comply with every third-party license.

### 2.2 Target users

1. Android users who want to view and control their phone from Windows.
2. Mobile gamers who want to stream gameplay through OBS.
3. YouTube and short-form creators who want phone recording and camera workflows.
4. Presenters and educators who need a larger screen and simple recording.
5. Power users who want multi-device sessions and a local automation interface.

### 2.3 Initial platform scope

**In scope for the first product line:**
- Android phones and tablets.
- Windows x64 desktop receiver.
- USB connection, initially through ADB; AOA is a later experimental option.
- Wi-Fi connection, initially through wireless ADB where supported; direct companion-app transport is a later phase.
- OBS window capture as the broad-compatibility integration.

**Not in the initial release:**
- iOS mirroring. It may be assessed as a separate future programme after reviewing Apple's supported APIs and platform requirements.
- Remote internet relay or cloud streaming.
- Rooting, privilege escalation, bypassing Android capture restrictions or hidden capture.
- Silent installation or replacement of USB drivers.
- Claims of universal 4K/120 FPS support.

The working name “LightCam” must be checked for trademark, domain and app-store conflicts before a public commercial release.

## 3. Goals, non-goals and success measures

### 3.1 Product goals

- Detect and identify authorized Android devices.
- Start and stop a mirroring session reliably.
- Display a phone's screen with controllable resolution, frame rate and bitrate.
- Support USB as the primary low-latency transport.
- Support Wi-Fi as a convenient secondary transport.
- Forward supported device audio and optionally microphone audio.
- Support keyboard and mouse control where the chosen Android transport permits it.
- Provide screen recording and OBS-friendly output.
- Expose useful diagnostics for support and performance tuning.
- Preserve a clear path to an independent Android sender and custom transport.

### 3.2 Non-goals for V1

- Matching every proprietary DouWan feature.
- Implementing every USB chipset/vendor combination.
- Supporting all Android vendors equally on day one.
- Building a complete OBS replacement.
- Developing a custom video codec.
- Guaranteeing no dropped frames on hardware that cannot sustain the selected profile.
- Supporting protected/secure app content that Android intentionally prevents from being captured.

### 3.3 Initial engineering targets (targets, not guarantees)

The first hardware reference is the user's PC: Intel Core i3-9100F, 8 GB RAM, NVIDIA GT 710 2 GB, Windows 10. Its exact Windows build, GPU driver, decoder support and installed toolchain must be audited before selecting release dependencies.

| Metric | Initial target | Measurement method |
|---|---:|---|
| First usable frame | Within 5 seconds after a successful authorized connection | Timestamp connection-ready to first rendered frame |
| Baseline stream | 720p at 30 FPS for 10 minutes | Delivered FPS, decoder errors, render drops, CPU/RAM |
| Stretch stream | 720p at 60 FPS if phone and PC support it | Same metrics; no guarantee before testing |
| USB latency | Establish a repeatable baseline; aim for median below 100 ms on reference setup | Camera/LED or timestamped glass-to-glass test |
| Tail latency | Record p95; initial goal below 200 ms on reference setup | Same test, at least 100 samples |
| Display-frame drops | Target below 1% over a 10-minute steady-state run | Count received, decoded, presented and intentionally dropped frames separately |
| Audio/video sync | Target within ±100 ms where both tracks are available | Clapper/flash or timestamp-based test |
| Reconnection | Recover within 10 seconds after a transient cable/network interruption where the OS permits | Automated disconnect/reconnect test |
| Stability | 30-minute continuous session without app crash or unbounded memory growth | Soak test |

Targets must be revised using actual measurements. The UI must distinguish requested FPS from achieved FPS.

## 4. User experience and functional requirements

Priority labels: **P0** = required for the first usable release; **P1** = next; **P2** = advanced/future.

### 4.1 Device discovery and connection

- **FR-CON-001 (P0):** Discover Android devices through ADB and parse serial, state, model and transport where available.
- **FR-CON-002 (P0):** Display clear states: disconnected, connecting, authorization required, connected, streaming, reconnecting, unsupported and error.
- **FR-CON-003 (P0):** Allow the user to choose a device and explicitly start/stop a session.
- **FR-CON-004 (P0):** Explain ADB authorization and never bypass the Android authorization prompt.
- **FR-CON-005 (P0):** Detect offline and unauthorized devices and provide actionable guidance.
- **FR-CON-006 (P1):** Wireless ADB pairing/connection with an explicit user action and visible endpoint.
- **FR-CON-007 (P1):** Recover from transient disconnects without creating duplicate processes.
- **FR-CON-008 (P2):** AOA transport prototype for compatible devices, with capability detection and ADB fallback.
- **FR-CON-009 (P2):** Manage multiple devices and simultaneous sessions; premium entitlement may set the supported concurrent-session limit.

### 4.2 Mirroring and video

- **FR-VID-001 (P0):** Start a stable screen stream using the selected engine.
- **FR-VID-002 (P0):** Provide 720p30 and 1080p30 profiles where supported; provide 720p60 as a tested option where stable.
- **FR-VID-003 (P0):** Provide bitrate selection with sensible defaults and guardrails.
- **FR-VID-004 (P0):** Support orientation and resolution changes without crashing the session.
- **FR-VID-005 (P0):** Show requested and achieved resolution/FPS/bitrate separately.
- **FR-VID-006 (P1):** H.264 support across the baseline path.
- **FR-VID-007 (P1):** HEVC/H.265 when both sender and receiver support it; fall back automatically only with user-visible status.
- **FR-VID-008 (P1):** Hardware decoding when the GPU/driver supports the selected codec; software fallback otherwise.
- **FR-VID-009 (P1):** Fullscreen, aspect-ratio modes, fit/fill and rotation controls.
- **FR-VID-010 (P1):** Latest-frame display policy for interactive preview, with bounded queues and metrics.
- **FR-VID-011 (P2):** 1440p/4K and 90/120 FPS options only when device, transport, driver and display capability tests pass.

### 4.3 Input and device control

- **FR-INP-001 (P0):** Basic keyboard/mouse control where supported by the active engine and Android version.
- **FR-INP-002 (P1):** Clipboard text synchronization with a user-controlled setting.
- **FR-INP-003 (P1):** Configurable hotkeys for fullscreen, screenshot, recording and mute.
- **FR-INP-004 (P2):** Gamepad and per-game key mapping profiles.
- **FR-INP-005 (P2):** Multi-touch mapping only where the platform and transport can support it accurately.

### 4.4 Audio

- **FR-AUD-001 (P0):** Offer audio forwarding when supported by the Android version and selected engine.
- **FR-AUD-002 (P0):** Separate mute/volume controls for device playback and PC output.
- **FR-AUD-003 (P1):** Optional microphone capture with explicit permission and a visible active-microphone indicator.
- **FR-AUD-004 (P1):** Keep audio and video timestamps aligned; report sync offset.
- **FR-AUD-005 (P2):** Advanced audio routing/mixing and multiple tracks.
- **FR-AUD-006 (P2):** Bluetooth audio workflows only after device/OS compatibility tests.

Android playback capture is conditional. The source app's audio usage and capture policy can prevent capture; LightCam must report this as a limitation, not promise every game's audio or teammate voice chat will be available. Microphone capture needs its own permission flow.

### 4.5 Recording and creator workflow

- **FR-REC-001 (P0):** Start/stop local recording with an explicit destination and visible status.
- **FR-REC-002 (P0):** Record a stream without needlessly re-encoding when compatible encoded packets and timestamps can be muxed safely.
- **FR-REC-003 (P0):** Provide a transcode fallback only when necessary and supported.
- **FR-REC-004 (P1):** MP4/MKV choices based on codec/audio compatibility.
- **FR-REC-005 (P1):** Screenshot capture and recording-file management.
- **FR-REC-006 (P1):** OBS window-capture workflow with a documented recommended layout.
- **FR-REC-007 (P2):** Virtual camera output using a supported Windows API on supported Windows builds.
- **FR-REC-008 (P2):** Advanced multi-track recording, scene presets and recording profiles.

### 4.6 Diagnostics and settings

- **FR-DIA-001 (P0):** Structured logs with timestamps, component, severity and session ID.
- **FR-DIA-002 (P0):** Performance panel showing received/decoded/presented FPS, dropped frames, bitrate, latency estimate, CPU/GPU use where available and memory.
- **FR-DIA-003 (P0):** Exportable diagnostic bundle with serials and personal data redacted by default.
- **FR-DIA-004 (P1):** Detect decoder/backend capabilities and explain why a hardware path was not selected.
- **FR-DIA-005 (P1):** Save stream presets locally.
- **FR-DIA-006 (P2):** Per-game profiles and automated quality adjustment.

### 4.7 Local API and automation

- **FR-API-001 (P2):** Optional loopback-only REST/WebSocket API for local automation.
- **FR-API-002 (P2):** Require a random local token or equivalent authentication; do not expose an unauthenticated listener on the LAN.
- **FR-API-003 (P2):** Commands must be allowlisted (list devices, start/stop session, query status, select a preset) and validated.
- **FR-API-004 (P2):** API starts disabled by default and is visible in settings when enabled.

## 5. Free Core and Advanced feature model

The core product must be genuinely useful. Paid entitlements must not break or degrade an existing basic mirroring session.

### 5.1 Proposed Free Core

- One active device session.
- USB ADB mirroring and supported Wi-Fi ADB mirroring.
- Standard resolution/FPS profiles up to the tested hardware capability (initially 720p30/60 and 1080p30 where stable).
- Basic device control where supported.
- Basic audio forwarding where supported.
- Local recording and screenshots, subject to tested implementation scope.
- OBS window capture.
- No watermark, no advertisements and no mandatory account.
- Local-first operation; no internet required for local mirroring.

### 5.2 Proposed Advanced features

- Multiple simultaneous phones and multi-device layouts.
- Higher resolution/high-refresh profiles (1440p/4K/90/120 only when hardware permits).
- Advanced audio routing and multiple tracks.
- Advanced recording profiles and multi-track output.
- Virtual camera output on supported Windows versions.
- Local automation API, macros and custom hotkeys.
- Advanced per-game profiles, overlays and session presets.
- Extended diagnostics and creator workflow conveniences.

No premium feature may claim to override hardware, Android permissions, app capture policies or Windows restrictions. Pricing, one-time vs subscription billing, offline activation grace period and refund policy remain product decisions for a later stage.

## 6. Recommended technical architecture

### 6.1 High-level architecture

```text
ANDROID PHONE                                      WINDOWS PC
+--------------------------+                      +----------------------------+
| Capture source           |                      | LightCam Desktop (Qt 6)     |
|  - scrcpy server (Phase 1)|                      |  - Device/session UI       |
|  - MediaProjection (later)|                      |  - Settings/profiles       |
|                          |                      |  - Diagnostics             |
| Hardware encoder         |                      +-------------+--------------+
|  - MediaCodec             |                                    |
|                          |                                    v
| Audio source              |                      +----------------------------+
|  - playback capture       |                      | Transport adapters         |
|  - microphone (optional)  |                      |  - ADB                     |
|                          |                      |  - Wi-Fi                   |
| Input/control receiver    |<-------------------->|  - AOA (experimental)      |
+------------+-------------+                      +-------------+--------------+
             |                                                    |
             +---------------- encoded media/control ------------+
                                                                  v
                                                     +--------------------------+
                                                     | Media pipeline           |
                                                     | - demux/framing          |
                                                     | - FFmpeg decoder         |
                                                     | - timestamps/queues      |
                                                     +------------+-------------+
                                                                  v
                                                     +--------------------------+
                                                     | Renderer                 |
                                                     | - D3D11 preferred        |
                                                     | - tested fallback        |
                                                     +------------+-------------+
                                                                  v
                                                     +--------------------------+
                                                     | Audio / recording / OBS  |
                                                     | WASAPI / mux / outputs   |
                                                     +--------------------------+
```

### 6.2 Technology decisions

| Layer | Recommended choice | Notes |
|---|---|---|
| Windows UI | C++20 + Qt 6 Widgets | Native desktop UI; use only modules compatible with selected licensing approach |
| Build | CMake + MSVC x64 | Pin toolchain versions after environment audit |
| Desktop architecture | MVVM-like presentation separation / service interfaces | Keep UI out of capture/transport/decoder implementation |
| Initial engine | Official scrcpy release as a managed external process | Fastest safe baseline; first prototype may open a separate scrcpy window |
| Device discovery | ADB command adapter | Parse output; never assume a fixed device serial |
| Android companion | Kotlin | Separate project introduced after desktop baseline |
| Android capture | MediaProjection | Requires user approval and lifecycle handling |
| Android encoding | MediaCodec | Prefer hardware codec only after capability probing |
| Video decode | FFmpeg LGPL-compatible build or Windows media APIs | Decide after codec/driver spike and license review |
| Renderer | D3D11 renderer abstraction; tested fallback | Avoid assuming the GT 710 supports every codec/profile |
| Windows audio | WASAPI | Separate playback, capture and monitoring routes |
| Recording | Encoded-packet muxing where valid; controlled transcode fallback | Preserve timestamps; avoid copying OBS internals into proprietary code without license review |
| Virtual camera | Media Foundation virtual camera where supported | Platform-gated; Windows build 22000+ is required for the cited API |
| Local automation | Loopback-only service, introduced later | Authenticated, disabled by default |

### 6.3 Why this architecture

- Qt/C++ provides a native Windows UI and access to native media and graphics APIs.
- The scrcpy project provides a working baseline and a high-quality engineering reference. The first milestone should use the official release, not a rushed fork.
- MediaProjection and MediaCodec provide an official path for a future independent Android sender.
- AOA may enable debugging-free USB accessory communication on compatible devices, but support is device-dependent and needs a dedicated proof of concept.
- A modular decoder and renderer allow hardware acceleration to be added without coupling the UI to a specific GPU.

## 7. Module architecture and repository structure

Use one repository initially, with explicit module boundaries.

```text
LightCam/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── LICENSE                         # Decide before public release
├── THIRD_PARTY_NOTICES.md
├── SECURITY.md
├── CONTRIBUTING.md
├── docs/
│   ├── PRD.md
│   ├── ARCHITECTURE.md
│   ├── ROADMAP.md
│   ├── ADR/                         # Architecture decision records
│   ├── protocol/
│   ├── testing/
│   └── release/
├── src/
│   ├── app/                         # Entry point, startup/shutdown
│   ├── ui/                          # Qt windows, views, view-models
│   ├── core/                        # Domain types, session state machine
│   ├── device/                      # Device model and discovery
│   ├── transport/
│   │   ├── adb/
│   │   ├── wifi/
│   │   └── aoa/                     # Experimental; disabled by default
│   ├── engine/
│   │   ├── interface/
│   │   ├── scrcpy_process/           # External process adapter
│   │   └── lightcam_receiver/        # Future independent receiver
│   ├── media/
│   │   ├── framing/
│   │   ├── decoder/
│   │   ├── renderer/
│   │   ├── audio/
│   │   └── timing/
│   ├── recording/
│   ├── obs/
│   ├── diagnostics/
│   ├── settings/
│   ├── licensing/                   # Entitlement interface; no billing in MVP
│   └── security/
├── android/
│   └── LightCamSender/               # Kotlin companion, later milestone
├── third_party/
│   ├── manifests/                    # URLs, versions, licenses, hashes
│   └── README.md
├── resources/
├── scripts/
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── device/
│   └── performance/
└── packaging/
```

### 7.1 Responsibilities and interfaces

- **DeviceService:** discover devices and expose immutable `DeviceDescriptor` objects.
- **ConnectionManager:** select and own one transport session; handle connect/disconnect/reconnect.
- **TransportAdapter:** common interface for ADB, Wi-Fi and experimental AOA.
- **EngineAdapter:** starts/stops the selected mirroring engine and reports capabilities.
- **SessionManager:** owns the session state machine and prevents duplicate sessions.
- **MediaPipeline:** packet framing, codec discovery, decoder lifecycle, timestamps and bounded queues.
- **Renderer:** presents decoded frames and reports presentation timing.
- **AudioService:** manages output/capture routes and audio synchronization.
- **RecordingService:** muxes available encoded streams or invokes a documented transcode path.
- **DiagnosticsService:** structured logs and metrics.
- **SettingsService:** validated local profiles and preferences.
- **EntitlementService:** optional future license checks; core functionality must not depend on an account server.

### 7.2 Session state machine

```text
Idle -> Discovering -> DeviceSelected -> Authorizing -> Connecting
     -> StartingEngine -> Streaming -> Reconnecting -> Streaming
     -> Stopping -> Idle

Any active state may transition to Error, then to Idle after cleanup.
```

All process, socket, decoder and renderer resources must be released on stop/error. Reconnection must not leave orphaned ADB or scrcpy processes.

## 8. Transport and protocol plan

### 8.1 Phase 1: ADB transport

Use ADB for the first reliable USB and wireless proof of concept. Show the user when USB debugging is required and ask them to approve the RSA authorization dialog on the phone. Use only official Android platform-tools and the official scrcpy release. Do not hide the authorization step.

### 8.2 Phase 2: AOA proof of concept

AOA is an optional compatibility path, not a universal replacement for ADB. The Android platform documentation notes that accessory mode is hardware-dependent and not every device supports it. Prototype on the user's Samsung phone before committing to a production implementation. Never silently replace a phone's USB driver. Any driver change must be explicit, signed where required, reversible and documented.

### 8.3 Phase 3: direct local Wi-Fi

For the independent companion app, design local pairing with:
- Explicit user-initiated pairing.
- QR code or short-lived pairing code.
- Short-lived pairing token and device identity.
- TLS-protected control channel with pinned identity/fingerprint.
- Separate media and control paths where appropriate.
- No cloud relay in the core product.
- Revoke/unpair controls.

Use TCP/TLS first for a straightforward secure prototype. Evaluate RTP/UDP or another low-latency media transport only after measuring TCP behaviour under real Wi-Fi conditions. Do not invent a complex protocol before the first stream works.

### 8.4 Versioned packet framing for the independent engine

Before implementing custom media transport, write a protocol specification and tests. A packet should include at least:
- Protocol version and message type.
- Session identifier.
- Track identifier (video/audio/control/metadata).
- Sequence number.
- Presentation timestamp and, where required, decode timestamp.
- Payload length and flags.
- Codec configuration/extradata messages.

Reject invalid lengths, unsupported versions, duplicate/replayed control requests and malformed messages. Bound all queues and memory allocations.

## 9. Low-latency media design

1. Encode on the phone using MediaCodec when the independent sender is introduced; do not send raw full-resolution bitmaps over USB/Wi-Fi as the normal path.
2. Probe encoder and decoder capabilities before selecting H.264/HEVC profiles.
3. Prefer hardware decode when the device/driver supports the requested profile; retain software fallback.
4. Keep capture, transport, decode, render, audio and recording work off the UI thread.
5. Use bounded queues. The interactive preview may discard stale decoded frames to show the newest frame; recording must use a separate timestamp-aware path so preview frame dropping does not corrupt the recording.
6. Preserve timestamps across capture, transport, decode, render and mux.
7. Avoid unnecessary pixel-format conversions and copies; measure before implementing zero-copy paths.
8. Show received FPS, decoded FPS, presented FPS and drops separately.
9. Expose buffer policy and audio buffer size only when the user can understand their effect.
10. Never claim a profile achieved its requested rate unless measured output confirms it.

## 10. Android companion application requirements

The independent sender is a later milestone; it is not required to get the first desktop prototype working.

- Kotlin Android application with a clear connect/status screen.
- MediaProjection permission flow initiated by the user.
- Correct media-projection foreground-service lifecycle.
- Register and handle projection stop callbacks; release virtual display, surfaces, codecs and sockets cleanly.
- Use MediaCodec with capability checks and safe fallback.
- Handle orientation/resolution changes by resizing/reconfiguring the virtual display and surface correctly.
- Request microphone permission only when microphone capture is enabled.
- Use AudioPlaybackCapture only when Android and the source app permit it; explain unavailable audio without attempting to bypass capture restrictions.
- Show a persistent capture indicator/notification while capture is active.
- Stop streaming immediately when the user stops it or the system revokes the projection.
- Never capture protected/secure app surfaces by bypassing Android restrictions.

For apps targeting Android 14/API 34 or higher, MediaProjection consent is required for each capture session and a MediaProjection instance must not be reused to create multiple virtual displays. The implementation must follow the current Android guidance for foreground services and callbacks.

## 11. Windows rendering, OBS and operating-system compatibility

### 11.1 Rendering

- Use a renderer interface so D3D11 and fallback backends can be tested independently.
- Do not assume the NVIDIA GT 710 supports H.265, 4K or high-refresh decode. Inspect the exact device ID, driver and codec capability at runtime.
- The user's i3-9100F has no Intel integrated graphics; do not select an Intel iGPU path on that machine.
- A software decode fallback must be available at reduced resolution/FPS.

### 11.2 OBS

- V1: document and test OBS Window Capture with the LightCam preview window or the engine window.
- Later: implement virtual camera only for supported Windows builds and with an appropriate supported API.
- The cited Media Foundation virtual-camera API requires Windows build 22000 or later. Windows 10 machines must retain window-capture fallback.
- Do not link OBS `libobs` into the proprietary application without a GPL compliance decision. Prefer standard window capture, a documented external OBS workflow or a separately licensed/open-source integration component.

## 12. Security, privacy and reliability

- All ADB actions must target the selected device and use validated arguments; never concatenate untrusted strings into a shell command.
- Store settings locally. Do not upload screen content, recordings or device identifiers.
- Telemetry is off by default; any future opt-in must be explicit and documented.
- Diagnostic exports redact serial numbers, usernames, file paths and local IPs unless the user chooses to include them.
- The local automation API binds to loopback only, starts disabled and requires authentication.
- Wireless pairing must be authenticated and revocable.
- Do not expose control endpoints to the public internet.
- Do not request root, exploit Android, bypass capture protections or install hidden components.
- Driver installation must be separate, explicit, signed where required and reversible. No silent USB driver replacement.
- Use safe updater verification, signed releases and dependency hashes.
- Handle malformed stream packets, disconnects and decoder errors without crashing the desktop application.

## 13. Licensing and third-party compliance plan

This section is an engineering checklist, not legal advice. Obtain a license review before distributing paid binaries.

- **Qt 6:** choose a licensing path before public distribution. If using LGPL-licensed Qt modules for a closed-source app, satisfy LGPL obligations, including appropriate dynamic-linking/replacement and notice requirements. Avoid modules that are GPL-only under the selected Qt release unless the product's licensing plan is compatible. A commercial Qt license is another path.
- **scrcpy:** the official repository identifies Apache-2.0. Preserve required license/notice material and audit bundled dependencies. Prefer using the official release as an external process for the first milestone.
- **FFmpeg:** standard components are LGPL, while optional GPL/non-free configuration choices change the compliance position. Pin a reviewed build configuration, avoid GPL/non-free flags unless the product licensing decision explicitly allows them, distribute notices/source offers as required and keep build configuration records.
- **OBS:** OBS is GPLv2. Do not copy/rename DouWan's OBS-derived DLLs or link `libobs` into a proprietary LightCam executable without a compatibility decision. Prefer OBS interop that does not incorporate libobs into LightCam; alternatively create a separately governed GPL component.
- **Drivers and codecs:** inventory each binary, driver, SDK, codec and patent/patent-pool issue. Keep `THIRD_PARTY_NOTICES.md`, versions, source URLs, hashes and license texts.
- **Branding:** do not use DouWan's name, UI assets, icons, logos or proprietary strings in LightCam.

## 14. Development roadmap and exit criteria

### Phase 0 — Environment and evidence audit

**Work:** Inspect Windows edition/build, architecture, CPU, GPU device ID/driver, RAM, available disk space, USB ports, ADB, Qt, CMake, MSVC and Android device Android version. Inspect the user-supplied DouWan notes as hypotheses only; do not alter DouWan or its drivers.

**Exit criteria:** An environment report, supported build toolchain, known device/OS facts and a list of blocked features.

### Phase 1 — Device and engine proof of concept

**Work:** Install/configure official platform-tools and official scrcpy from their official sources. Confirm USB authorization, enumerate the Samsung M17, start/stop mirroring and test audio/control capabilities. Use 720p30 first. Keep scrcpy as a managed external process.

**Exit criteria:** Repeatable connect/start/stop/reconnect; no orphan processes; 10-minute test log; actual FPS/CPU/RAM observations. The first prototype may open a separate scrcpy window; do not claim the video is embedded in LightCam.

### Phase 2 — LightCam desktop shell

**Work:** Qt application, device list, status state machine, connect/disconnect, profiles, structured logs, diagnostics and process supervision.

**Exit criteria:** App builds on the audited Windows toolchain; device discovery works; UI never blocks during connection; clean shutdown; unit tests pass.

### Phase 3 — Integrated media viewer

**Work:** Decide, using an architecture decision record, whether to reuse a compatible part of the scrcpy client, implement a dedicated receiver for the chosen engine, or keep the external window for the next release. Add codec/decoder adapter, renderer abstraction, timestamps and bounded queues.

**Exit criteria:** In-app preview works for the chosen supported path; correct rotation; metrics show received/decoded/presented FPS; disconnect/reconnect tests pass.

### Phase 4 — Audio and creator tools

**Work:** Playback audio, optional microphone, A/V sync, local recording, screenshots, file locations and OBS window-capture guide.

**Exit criteria:** 30-minute recording test; timestamp integrity; audio sync measurement; OBS captures the preview at the expected resolution.

### Phase 5 — Independent Android sender

**Work:** Kotlin app, MediaProjection, MediaCodec, explicit permission/foreground-service lifecycle, status UI, secure local pairing and initial transport.

**Exit criteria:** User-started capture works on Samsung M17 and a second test device; stop/revocation cleans resources; no crash after rotation or reconnect; supported audio behaviour documented.

### Phase 6 — AOA USB feasibility and compatibility

**Work:** Build a minimal AOA accessory-mode test on target phone(s), verify USB power/role and interface enumeration, validate data transfer and app launch flow. Keep ADB as fallback. Evaluate driver strategy without silent replacement.

**Exit criteria:** Written device support matrix; test proof with explicit user consent; recovery/uninstall procedure; no production claim until tested across several vendors.

### Phase 7 — Direct Wi-Fi transport

**Work:** Pairing QR/code, identity verification, encrypted transport, network loss recovery, bandwidth adaptation and diagnostics.

**Exit criteria:** Secure local pairing; revoke/unpair; no internet dependency; 30-minute LAN soak test; controlled behaviour under packet loss and bandwidth variation.

### Phase 8 — Advanced features and entitlements

**Work:** Multiple devices, advanced profiles, higher-resolution modes, advanced audio/recording, local automation API, virtual camera where supported and entitlement interface.

**Exit criteria:** Premium gating does not interfere with Free Core; local API secure by default; OS/hardware restrictions are surfaced accurately.

### Phase 9 — Release hardening

**Work:** Installers, code signing strategy, updater, crash handling, accessibility, license audit, dependency inventory, security review, documentation and release tests.

**Exit criteria:** Clean install/uninstall, signed artifacts where available, reproducible build notes, third-party notices, test report and support matrix.

## 15. Test strategy

### 15.1 Unit tests

- ADB output parsing, including unauthorized/offline/no-device cases.
- Command construction and argument validation.
- Session state transitions.
- Profile validation and bounds.
- Packet framing/parser limits.
- Timestamp conversion and audio/video sync logic.
- License/entitlement interface using a mock provider.
- Redaction of diagnostic data.

### 15.2 Integration tests

- ADB device discovery and authorization.
- Engine startup, shutdown and crash recovery.
- Renderer lifecycle and orientation changes.
- Recording and muxing with generated sample streams.
- Audio device switching and muting.
- Settings migration.
- Installer upgrade and clean uninstall.

### 15.3 Device matrix

Start with Samsung M17. Add at least one Google/Pixel-family device and one other Android vendor before claiming broad support. Record Android version, security patch level, USB mode, supported AOA feature, encoder capabilities, audio restrictions and observed behaviour for each.

### 15.4 Performance matrix

Run 720p30, 720p60, 1080p30 and only then 1080p60. Test USB and Wi-Fi independently. Record:
- Source/received/decoded/presented frames.
- Decoder and renderer drops separately.
- Median and p95 end-to-end latency.
- Bitrate and network/USB reconnect events.
- CPU, GPU, RAM, temperature and battery drain where observable.
- Audio/video sync offset.

### 15.5 Failure cases

- USB cable removed while streaming.
- Phone locked/unlocked and rotated.
- ADB authorization revoked.
- Phone enters battery saver or thermal throttling.
- Encoder/decoder does not support requested codec/profile.
- Secure screen or app disallows capture.
- Wi-Fi changes or drops.
- Windows audio device removed.
- Recording disk becomes full.
- App closes during a live session.

## 16. Release acceptance criteria for LightCam 1.0

LightCam 1.0 is ready only when:

1. A clean Windows install can discover an authorized Android device.
2. The user can start/stop a stable USB mirroring session.
3. The app reports real rather than merely requested resolution/FPS.
4. A 10-minute 720p30 test completes without a crash or orphan process.
5. Audio behaviour is documented per device/Android version and not falsely advertised.
6. Recording produces a playable file with valid timestamps where recording is included in the release.
7. OBS Window Capture works using the documented steps.
8. Diagnostics can be exported with sensitive details redacted by default.
9. The installer does not silently replace drivers or install hidden services.
10. Third-party dependency versions and licenses are documented.

## 17. Open product decisions

These do not block Phase 0 or Phase 1, but must be decided before public release:

- Final source-code license and whether the core source will be public.
- Premium pricing model and payment provider.
- Whether Premium is offline-activated or account-based.
- Final Windows minimum version after testing the user's build and chosen Qt/toolchain versions.
- Whether virtual camera ships in 1.x or later.
- Whether the first integrated viewer reuses scrcpy client components or uses a distinct LightCam receiver.
- Android minimum version after testing MediaProjection and MediaCodec behaviour.
- Whether iOS is a future product or explicitly out of scope.
- Trademark/domain availability for “LightCam”.

## 18. Reference documentation

- Android MediaProjection: https://developer.android.com/reference/android/media/projection/MediaProjection
- Android 14 MediaProjection behaviour: https://developer.android.com/about/versions/14/behavior-changes-14
- Android MediaCodec: https://developer.android.com/reference/android/media/MediaCodec
- Android playback capture: https://developer.android.com/media/platform/av-capture
- Android Open Accessory: https://source.android.com/docs/core/interaction/accessories/protocol
- Android USB accessory API: https://developer.android.com/develop/connectivity/usb/accessory
- scrcpy official repository: https://github.com/Genymobile/scrcpy
- scrcpy developer architecture: https://github.com/Genymobile/scrcpy/blob/master/doc/develop.md
- Qt licensing: https://doc.qt.io/qt-6/licensing.html
- FFmpeg licensing: https://ffmpeg.org/legal.html
- OBS licensing/help: https://obsproject.com/help
- Windows Media Foundation virtual camera: https://learn.microsoft.com/en-us/windows/win32/api/mfvirtualcamera/

---

# Appendix A — Implementation rules

1. Every phase must end with a buildable, tested state.
2. Do not generate the entire product in one huge code-generation pass.
3. Do not invent APIs, command-line options, capabilities or test results.
4. Inspect the actual installed tool versions and official documentation before selecting versions or flags.
5. Use feature flags for experimental AOA, direct sender, virtual camera and premium features.
6. Keep the first release simple: one device, one stream, USB, clear state and diagnostics.
7. Keep the UI responsive; no blocking ADB, process, decoder or network work on the UI thread.
8. Do not store or transmit captured screen content except when the user explicitly starts recording or streaming to a chosen destination.
9. Make cleanup and cancellation first-class requirements.
10. Record important technical decisions in `docs/ADR/`.
