# LightCam Troubleshooting Guide

- **Device shows `unauthorized`:** Unlock your phone and tap *Allow* on the RSA USB debugging prompt. LightCam never bypasses Android authorization.
- **HEVC or AV1 falls back to H.264 / Software Decode:** Legacy GPUs (such as NVIDIA GT 710 `GK208` PureVideo VP5) lack fixed-function HEVC/AV1 hardware decoders. Run `lightcam_diagnostics.exe --redact` to inspect exact D3D11 and Media Foundation profiles on your installed driver.
- **4K60 shows `[Upscaled]`:** A phone with a 1080p physical display cannot create native 4K detail; LightCam labels upscaled output honestly.
- **Recording reports `IncompleteCorrupted`:** Disk I/O backpressure caused `RecordingPacketQueue` to overflow or `stop_session()` ran without a clean producer-stop drain barrier. Use an SSD destination or lower bitrate.
- **Virtual Camera unavailable on Windows 10:** `MFCreateVirtualCamera` requires Windows 11 Build 22000+. Use OBS Window Capture on Windows 10.
