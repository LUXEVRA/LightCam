# LightCam Transport Architecture

**Document:** `docs/TRANSPORT_ARCHITECTURE.md`  
**Milestone:** Milestone 4 — Transport Layer + Recording Coordinator  
**Date:** 6 December 2026

## 1. Modular Interface Hierarchy (`src/transport/transport_interfaces.hpp`)

- `ITransportDiagnostics` — Exposes byte/packet counters, reconnect counts, parse errors, sequence discontinuities, and authoritative `TransportSecurityStatus`.
- `ITransportAdapter` — Unified lifecycle (`discover_endpoints`, `connect`, `reconnect`, `disconnect`) and framed LCMP v1 `send_packet` / `poll_receive_packets`.
- `IUsbTransport` — USB specialization separating official ADB (`UsbAdb`) from feature-flagged experimental AOA (`UsbAoaExperimental`, disabled by default).
- `IWirelessTransport` — LAN wireless specialization adding explicit pairing, certificate fingerprint pinning, revocation, and public-interface guards.
- `IConnectionManager` — High-level transport selection and clean shutdown coordinator.

## 2. Security Authority Rule

`TransportSecurityStatus` (`is_encrypted`, `peer_authenticated`, `tls_provider_name`, `cipher_suite`, `peer_fingerprint`) is populated **exclusively** by the authenticated transport implementation. Wire-level hints such as LCMP `FlagEncryptedLink` are never trusted as proof of encryption.

## 3. Milestone 4.1 Feature Status Matrix

| Feature | Status | Notes |
|---|---|---|
| LCMP v1 framing & overflow-safe per-stream sequence tracking | **Implemented (Portable C++20)** | Verified in Debug, Release, and ASan/UBSan |
| ADB resumable partial-write bridge (`AdbTransportBridge`) | **Implemented (Portable C++20)** | Verified with scripted would-block socket mock; live Windows/Android run `NOT TESTED` |
| Wireless challenge + OOB fingerprint pairing state machine | **Implemented (Portable C++20)** | Live mDNS/UDP discovery & SChannel/OpenSSL TLS backend `NOT_IMPLEMENTED` |
| `NetworkQualityEstimator` + non-finite ABR validation | **Implemented (Portable C++20)** | Live Wi-Fi/USB measurements `NOT TESTED` |
| `RecordingCoordinator` + backpressure + drain barrier | **Implemented (Portable C++20)** | `NotImplementedProductionMuxer` returns `NOT_IMPLEMENTED`; `MockContainerMuxer` isolated in `tests/mocks/` |
