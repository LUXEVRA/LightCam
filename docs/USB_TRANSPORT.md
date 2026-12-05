# LightCam USB Transport Specification (ADB & Experimental AOA)

**Document:** `docs/USB_TRANSPORT.md`  
**Implementation:** `src/transport/adb_transport.hpp`, `src/transport/adb_transport.cpp`  
**Date:** 6 December 2026

## 1. Primary Path: Official ADB Bridge (`AdbTransportBridge`)

- **Discovery & Authorization:** Runs `adb version` and `adb devices -l` via isolated `IAdbProcessRunner`. Explicitly distinguishes `device` (authorized), `unauthorized` (RSA prompt pending), and `offline` without silently bypassing USB debugging prompts.
- **Socket Forwarding & LCMP Framing:** Sets up `adb -s <serial> forward tcp:<port> localabstract:<socket>`, connects loopback via `IStreamSocket`, and transfers LCMP v1 packets using Milestone 3's `serialize_packet` and `PacketStreamParser` with full partial-write and partial-read handling.
- **Lifecycle & Cleanup:** Detects peer disconnect, tracks reconnect attempts, and removes port forwards (`adb forward --remove`) cleanly on disconnect.

## 2. Experimental Path: Android Open Accessory (AOA)

- Strictly separated from ADB (`TransportMode::UsbAoaExperimental`), disabled by default behind feature flags, and device-dependent.
- LightCam **never** silently installs or replaces OEM USB drivers.
