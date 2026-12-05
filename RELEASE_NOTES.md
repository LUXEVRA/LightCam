# LightCam Release Notes — `1.0.0-rc2`

**Date:** 6 December 2026  
**Designation:** Release Candidate (`1.0.0-rc2`) — **Not yet declared production `v1.0.0`** until GitHub Actions builds and physical Android-to-Windows streaming benchmarks pass end-to-end.

## Highlights in `1.0.0-rc2`
- **Verified Playable Matroska (`.mkv`) Passthrough Recording:** Upgraded `MkvPassthroughMuxer` with real Annex-B → ISO/IEC 14496-15 `AVCDecoderConfigurationRecord` (`CodecPrivate`) and 4-byte length-prefixed AVCC `SimpleBlock` conversion; verified with real `ffmpeg`-encoded 1920×1080 H.264 frames via both `ffprobe` and full `ffmpeg -v error -f null -` decoding (zero decode errors).
- **Android Audio & Readiness Handshake:** Added `RECORD_AUDIO` and `FOREGROUND_SERVICE_MICROPHONE` permissions, runtime permission handling, `AndroidAudioCapture` integration into `MediaProjectionCaptureService`, and `ReceiverReady` / `StreamConfigAck` handshake gating.
- **Hardened Windows & Android CI:** `.github/workflows/windows-msvc-ci.yml` installs Qt 6.7 (`MSVC 2022 x64`), enforces `-DLIGHTCAM_REQUIRE_QT_UI=ON` so `LightCamDesktop.exe` is never silently skipped, builds and verifies `LightCamSender-debug.apk`, and uploads portable Windows and Android artifacts.
- **Full Historical Commit Chain Preserved:** All 10+ historical commits from `b145dc2` forward remain intact with zero history rewrites.

## Remaining Blockers Before Final `v1.0.0` Tag
1. Execute `.github/workflows/windows-msvc-ci.yml` on GitHub Actions to verify MSVC x64 + Qt 6 Windows binaries and `LightCamSender-debug.apk`.
2. Link a production TLS library (Windows SChannel or OpenSSL) into `ITlsProvider` and optional LGPL FFmpeg `libavformat` for `.mp4` muxing.
3. Execute and record live end-to-end physical hardware tests across all six video profiles (`1080p30/60`, `1440p30/60`, `4K30/60`) on Windows 10 (`i3-9100F` / `GT 710` / `Samsung M17 5G`) and higher-tier hardware.
