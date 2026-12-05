# Third-Party Notices & License Compliance Inventory

LightCam respects every third-party license and maintains strict binary isolation where required.

| Component | License | Integration & Compliance Rule |
|---|---|---|
| **Qt 6 (Widgets, Core, Gui)** | LGPLv3 (or Commercial) | Dynamically linked DLLs; GPL-only Qt add-ons excluded; LGPLv3 relinking & notice obligations honored. |
| **Windows Media Foundation, Direct3D 11, DXGI, WASAPI, WinSock2** | Microsoft Windows Inbox OS APIs | Dynamically linked system libraries; zero third-party GPL obligations. |
| **FFmpeg (Optional Future MP4 Muxer / SW Fallback)** | LGPL v2.1+ | Must be compiled **strictly without `--enable-gpl` and `--enable-nonfree`**, dynamically linked as shared DLLs, with matching source & configure line distributed. |
| **OBS Studio** | GPLv2 | Never linked (`libobs`) into proprietary LightCam binaries; V1 uses OBS Window Capture; any future native OBS plugin must be a separate GPLv2 binary. |
| **Android SDK / AndroidX / Kotlin** | Apache-2.0 | Used in `android/LightCamSender/` per Apache-2.0 notice requirements. |
| **LightCam Native Matroska (MKV) Muxer** | LightCam First-Party | Pure C++20 EBML writer with zero external GPL dependencies. |
