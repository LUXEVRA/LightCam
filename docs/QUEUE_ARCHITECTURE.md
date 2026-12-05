# LightCam Queue Architecture & Concurrency Guarantees

**Document:** `docs/QUEUE_ARCHITECTURE.md`  
**Implementation:** `src/media/queues/spsc_ring_buffer.hpp`, `src/media/queues/media_branch_queues.hpp/.cpp`  
**Date:** 6 December 2026

## 1. Lock-Free Bounded SPSC Ring Buffer (`SpscRingBuffer<T>`)

- **Lock-free verification:** Uses `std::atomic<size_t>` with `static_assert(std::atomic<size_t>::is_always_lock_free)` on 64-bit targets.
- **Ownership & memory ordering:**
  - Producer thread exclusively writes `write_idx_` (`memory_order_relaxed` load, `memory_order_release` store) after emplacing into `slots_[w]`, and checks fullness via `read_idx_.load(memory_order_acquire)`.
  - Consumer thread exclusively writes `read_idx_` (`memory_order_relaxed` load, `memory_order_release` store) after moving out of `slots_[r]` and calling `slots_[r].reset()`, and checks emptiness via `write_idx_.load(memory_order_acquire)`.
- **False-sharing prevention:** `write_idx_` and `read_idx_` are separated onto distinct 64-byte cache lines (`alignas(64)`).
- **Immediate buffer lifetime release:** Resetting `std::optional<T>` on `try_pop()` immediately drops the `SharedImmutableBuffer` reference count so encoded 4K frames are never held hostage in unused ring slots.

## 2. Independent Preview vs. Recording Queues

| Property | `PreviewFrameQueue` | `RecordingPacketQueue` |
|---|---|---|
| **Default Capacity** | Shallow bounded ring (e.g., 4–8 frames) | Deeper bounded ring (e.g., 128 packets for disk bursts) |
| **Stale-Frame Policy** | `LowLatency`: drains older frames to present newest; `Normal`: drops frames older than `max_frame_age_us` | **Never** discards stale frames |
| **Overflow / Loss Reporting** | Stale discards (`preview_stale_discarded`) counted separately from queue-full drops (`preview_processing_drops`) | Sets `recording_overflow_events` and permanently flags `recording_integrity_compromised = true` |
| **Payload Ownership** | Immutable `SharedImmutableBuffer` (zero-copy) | Shares exact same `SharedImmutableBuffer` (zero-copy) |

## 3. Queue-Full Ownership & Hardening Guarantees (Milestone 4)

- **Unmoved-on-Full Guarantee:** `SpscRingBuffer::try_push(T&& item)` checks ring fullness *before* invoking `slots_[w].emplace(std::move(item))`. When `try_push` returns `false`, `item` is guaranteed **unmoved** and remains fully owned by the caller.
- **Exception Specification:** `try_push(T&&)` uses `noexcept(std::is_nothrow_move_constructible_v<T>)` matching `std::optional::emplace`.
- **Overflow-Safe Capacity & Backpressure Validation:** `safe_next_power_of_two` clamps capacities into `[2, 1048576]` without bit-shift overflow, and `RecordingPacketQueue` clamps `backpressure_threshold` into `[1, max_size()]`.
