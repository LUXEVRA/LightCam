#pragma once

#include <atomic>
#include <cstddef>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <type_traits>
#include <vector>

namespace lightcam::media {

// Verified lock-free, wait-free bounded Single-Producer / Single-Consumer (SPSC) ring buffer.
//
// Concurrency, Overflow & Ownership Contract (Hardened in Milestone 4):
// - Capacity is clamped to [kMinCapacity, kMaxCapacity] and rounded up safely without
//   bit-shift integer overflow.
// - Single producer thread exclusively mutates write_idx_ (relaxed load, release store)
//   and reads read_idx_ with memory_order_acquire.
// - Single consumer thread exclusively mutates read_idx_ (relaxed load, release store)
//   and reads write_idx_ with memory_order_acquire.
// - Queue-full ownership rule: try_push(T&& item) checks fullness BEFORE moving from `item`.
//   If try_push returns false, `item` is guaranteed UNMOVED and still fully owned by the caller.
// - noexcept specification uses std::is_nothrow_move_constructible_v<T> because
//   slots_[w].emplace(std::move(item)) performs move-construction (not move-assignment).
template <typename T>
class SpscRingBuffer {
    static_assert(std::is_move_constructible_v<T>, "SpscRingBuffer element must be move-constructible");

public:
    static constexpr size_t kMinCapacity = 2U;
    static constexpr size_t kMaxCapacity = size_t{1} << 20; // 1,048,576 slots max (prevents overflow & unbounded RAM)

    explicit SpscRingBuffer(size_t requested_capacity)
        : capacity_(safe_next_power_of_two(requested_capacity)),
          mask_(capacity_ - 1),
          slots_(capacity_) {}

    SpscRingBuffer(const SpscRingBuffer&) = delete;
    SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;

    // Usable element capacity (one sentinel slot distinguishes full from empty).
    size_t max_size() const noexcept { return capacity_ - 1; }
    size_t raw_capacity() const noexcept { return capacity_; }

    // Lock-free push (Producer thread ONLY).
    // Returns false if full; on failure, `item` is NOT moved-from and remains intact in caller.
    bool try_push(T&& item) noexcept(std::is_nothrow_move_constructible_v<T>) {
        const size_t w = write_idx_.load(std::memory_order_relaxed);
        const size_t next_w = (w + 1) & mask_;
        if (next_w == read_idx_.load(std::memory_order_acquire)) {
            return false; // Full: `item` untouched
        }
        slots_[w].emplace(std::move(item));
        write_idx_.store(next_w, std::memory_order_release);
        return true;
    }

    // Copy overload for lvalue convenience (Producer thread ONLY).
    bool try_push(const T& item) noexcept(std::is_nothrow_copy_constructible_v<T>) {
        const size_t w = write_idx_.load(std::memory_order_relaxed);
        const size_t next_w = (w + 1) & mask_;
        if (next_w == read_idx_.load(std::memory_order_acquire)) {
            return false; // Full
        }
        slots_[w].emplace(item);
        write_idx_.store(next_w, std::memory_order_release);
        return true;
    }

    // Lock-free pop (Consumer thread ONLY). Returns std::nullopt if empty.
    // Explicitly resets the slot so SharedImmutableBuffer references are released immediately.
    std::optional<T> try_pop() noexcept(std::is_nothrow_move_constructible_v<T>) {
        const size_t r = read_idx_.load(std::memory_order_relaxed);
        if (r == write_idx_.load(std::memory_order_acquire)) {
            return std::nullopt; // Empty
        }
        std::optional<T> out(std::move(*slots_[r]));
        slots_[r].reset();
        read_idx_.store((r + 1) & mask_, std::memory_order_release);
        return out;
    }

    size_t size_approx() const noexcept {
        const size_t w = write_idx_.load(std::memory_order_acquire);
        const size_t r = read_idx_.load(std::memory_order_acquire);
        return (w - r) & mask_;
    }

    bool empty_approx() const noexcept { return size_approx() == 0; }

    static constexpr bool is_always_lock_free() noexcept {
        return std::atomic<size_t>::is_always_lock_free;
    }

    static constexpr size_t safe_next_power_of_two(size_t v) noexcept {
        if (v <= kMinCapacity) {
            return kMinCapacity;
        }
        if (v >= kMaxCapacity) {
            return kMaxCapacity;
        }
        size_t p = kMinCapacity;
        while (p < v && p < kMaxCapacity) {
            p <<= 1;
        }
        return p;
    }

private:
    const size_t capacity_;
    const size_t mask_;
    std::vector<std::optional<T>> slots_;

    alignas(64) std::atomic<size_t> write_idx_{0};
    alignas(64) std::atomic<size_t> read_idx_{0};
};

} // namespace lightcam::media
