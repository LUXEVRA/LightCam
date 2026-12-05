# LightCam Recording Coordinator & Integrity Architecture

**Document:** `docs/RECORDING_COORDINATOR.md`  
**Implementation:** `src/recording/recording_coordinator.hpp`, `src/recording/recording_coordinator.cpp`  
**Date:** 6 December 2026

## 1. Independent Recording Pipeline

`RecordingCoordinator` consumes Milestone 3's dedicated `RecordingPacketQueue` independently of `PreviewFrameQueue`. Preview stale-frame discards never drop packets from recording.

## 2. Integrity Verification (`RecordingIntegrityMonitor`)

- Tracks per-stream sequence gaps, out-of-order packets, monotonic timestamp regressions, keyframes, storage backpressure, muxer write errors, and `RecordingPacketQueue` overflows.
- Finalization returns `IntegrityStatus::CompleteVerified` **only** when zero gaps, zero regressions, zero overflows, and zero write errors occurred. Any packet loss forces `IncompleteCorrupted` or `AbortedError`.
- `MockContainerMuxer` is used strictly for portable unit tests and never writes invalid MP4/MKV files to disk.
