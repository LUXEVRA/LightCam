# LightCam Wireless Transport & TLS Architecture

**Document:** `docs/WIRELESS_TRANSPORT.md`  
**Implementation:** `src/transport/wireless_transport.hpp`, `src/transport/wireless_transport.cpp`  
**Date:** 6 December 2026

## 1. LAN-First Security Policy

- `WirelessTransportManager` enforces RFC1918 private LAN and loopback addresses by default (`allow_public_interfaces = false`), rejecting public IPs unless explicitly configured and authenticated.
- Pairing requires an explicit user pairing code and pinned peer certificate fingerprint (`TrustedDeviceRecord`). Revoking a trusted device immediately terminates any active session.

## 2. TLS Implementation Status (Zero Custom Crypto / Zero Fake TLS)

- **No custom cryptography:** `ITlsProvider` wraps established TLS libraries (Windows SChannel or OpenSSL) to be linked in a platform build milestone.
- **Current cloud build status:** `UnlinkedTlsProvider` is the default runtime backend when no TLS library is linked; it explicitly refuses unencrypted wireless connections and reports `CapabilityState::NotTested`.
- **Unit testing:** `MockTlsProvider` (clearly labelled unit-test-only) validates `TlsHandshakeState` transitions (`Idle → ClientHelloSent → Established` / `AuthFailed`), timeout handling, and peer revocation.
