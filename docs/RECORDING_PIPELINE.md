# LightCam Independent Recording Pipeline Design

**Document:** `docs/RECORDING_PIPELINE.md`  
**Implementation:** `src/media/queues/media_branch_queues.hpp/.cpp`  
**Date:** 6 December 2026

## 1. Architectural Separation from Preview

Live preview and local recording have conflicting objectives: preview must discard stale frames under load to keep glass-to-glass latency low, whereas recording must preserve every encoded packet, keyframe, and timestamp in exact order.

`MediaPipelineFanout` solves this with zero payload duplication:
1. Incoming encoded packets are wrapped once in `SharedImmutableBuffer`.
2. Preview receives a reference into `PreviewFrameQueue`.
3. When recording is active, `RecordingPacketQueue` receives an independent reference to the exact same immutable buffer.
4. Preview stale-frame discards release only preview's reference; recording retains every packet untouched for encoded-stream passthrough muxing (MP4/MKV).

## 2. Backpressure & Integrity Honesty

- **Storage backpressure:** When `RecordingPacketQueue` occupancy reaches `backpressure_threshold`, `RecordingPushResult::backpressure_active` signals the recording controller and diagnostics dashboard.
- **Explicit overflow reporting:** If disk I/O stalls long enough to fill the bounded recording queue, `RecordingPacketQueue::push()` returns `overflow_occurred = true`, increments `recording_overflow_events`, and sets `recording_integrity_compromised = true`.
- **Zero silent corruption:** LightCam must never report a recording as "complete" or "lossless" when `recording_integrity_compromised` is true.
