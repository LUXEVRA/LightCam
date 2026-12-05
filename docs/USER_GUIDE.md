# LightCam User Guide

## 1. Quick Start (USB ADB — Lowest Latency)
1. Enable **USB Debugging** on your Android device (Settings → Developer Options) and connect via USB.
2. Install `LightCamSender` on Android and launch `LightCamDesktop` on Windows.
3. In **Device Manager**, click **Scan ADB Devices**, approve the RSA debugging dialog on your phone, and click **Connect Selected**.
4. Open **Video Quality** to choose `AUTO QUALITY`, `AUTO PERFORMANCE`, `ULTRA QUALITY`, `LOW LATENCY`, or `CUSTOM` (all 6 profiles `1080p30/60`, `1440p30/60 QHD`, `4K30/60 UHD`, Native, and Custom are unlocked based on your real hardware—never paywalled).

## 2. Recording & OBS Studio
- Open **Recording Studio** and click **Start MKV Recording** for stream-copy Matroska passthrough recording on an independent queue (preview stale-frame discards never corrupt recordings).
- For **OBS Studio**, add a **Window Capture** source targeting `LightCam Preview`. On Windows 11 (Build 22000+), check **OBS Integration** for Media Foundation Virtual Camera availability.

## 3. Wireless LAN Pairing
- Wireless connections are restricted to private local networks (RFC1918/loopback) by default and require explicit out-of-band SHA-256 certificate fingerprint confirmation.
