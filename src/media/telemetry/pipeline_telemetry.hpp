#pragma once

#include <atomic>
#include <cstdint>

namespace lightcam::media {

struct PipelineTelemetrySnapshot {
    uint64_t preview_occupancy = 0;
    uint64_t preview_high_water_mark = 0;
    uint64_t preview_frames_queued = 0;
    uint64_t preview_frames_processed = 0;
    uint64_t preview_stale_discarded = 0;      // Intentional latency-cap discard
    uint64_t preview_processing_drops = 0;     // Unintended queue/decode/render drop

    uint64_t recording_occupancy = 0;
    uint64_t recording_high_water_mark = 0;
    uint64_t recording_packets_queued = 0;
    uint64_t recording_packets_written = 0;
    uint64_t recording_backpressure_events = 0;
    uint64_t recording_overflow_events = 0;
    bool recording_integrity_compromised = false;

    uint64_t packet_parse_errors = 0;
    uint64_t packet_size_errors = 0;
    uint64_t sequence_discontinuities = 0;

    uint64_t last_processing_duration_us = 0;
    uint64_t last_pipeline_latency_us = 0;
};

// Thread-safe atomic pipeline telemetry counters.
class PipelineTelemetry {
public:
    void set_preview_occupancy(uint64_t occ) noexcept {
        preview_occupancy_.store(occ, std::memory_order_relaxed);
        update_max(preview_high_water_, occ);
    }
    void set_recording_occupancy(uint64_t occ) noexcept {
        recording_occupancy_.store(occ, std::memory_order_relaxed);
        update_max(recording_high_water_, occ);
    }

    void inc_preview_queued(uint64_t n = 1) noexcept { preview_queued_.fetch_add(n, std::memory_order_relaxed); }
    void inc_preview_processed(uint64_t n = 1) noexcept { preview_processed_.fetch_add(n, std::memory_order_relaxed); }
    void inc_preview_stale_discarded(uint64_t n = 1) noexcept { preview_stale_discarded_.fetch_add(n, std::memory_order_relaxed); }
    void inc_preview_processing_drops(uint64_t n = 1) noexcept { preview_processing_drops_.fetch_add(n, std::memory_order_relaxed); }

    void inc_recording_queued(uint64_t n = 1) noexcept { recording_queued_.fetch_add(n, std::memory_order_relaxed); }
    void inc_recording_written(uint64_t n = 1) noexcept { recording_written_.fetch_add(n, std::memory_order_relaxed); }
    void inc_recording_backpressure(uint64_t n = 1) noexcept { recording_backpressure_.fetch_add(n, std::memory_order_relaxed); }
    void inc_recording_overflow(uint64_t n = 1) noexcept {
        recording_overflow_.fetch_add(n, std::memory_order_relaxed);
        recording_compromised_.store(true, std::memory_order_release);
    }

    void inc_parse_errors(uint64_t n = 1) noexcept { parse_errors_.fetch_add(n, std::memory_order_relaxed); }
    void inc_size_errors(uint64_t n = 1) noexcept { size_errors_.fetch_add(n, std::memory_order_relaxed); }
    void inc_sequence_discontinuities(uint64_t n = 1) noexcept { seq_discontinuities_.fetch_add(n, std::memory_order_relaxed); }

    void record_processing_duration_us(uint64_t us) noexcept { last_processing_us_.store(us, std::memory_order_relaxed); }
    void record_pipeline_latency_us(uint64_t us) noexcept { last_latency_us_.store(us, std::memory_order_relaxed); }

    PipelineTelemetrySnapshot snapshot() const noexcept {
        PipelineTelemetrySnapshot s;
        s.preview_occupancy = preview_occupancy_.load(std::memory_order_relaxed);
        s.preview_high_water_mark = preview_high_water_.load(std::memory_order_relaxed);
        s.preview_frames_queued = preview_queued_.load(std::memory_order_relaxed);
        s.preview_frames_processed = preview_processed_.load(std::memory_order_relaxed);
        s.preview_stale_discarded = preview_stale_discarded_.load(std::memory_order_relaxed);
        s.preview_processing_drops = preview_processing_drops_.load(std::memory_order_relaxed);

        s.recording_occupancy = recording_occupancy_.load(std::memory_order_relaxed);
        s.recording_high_water_mark = recording_high_water_.load(std::memory_order_relaxed);
        s.recording_packets_queued = recording_queued_.load(std::memory_order_relaxed);
        s.recording_packets_written = recording_written_.load(std::memory_order_relaxed);
        s.recording_backpressure_events = recording_backpressure_.load(std::memory_order_relaxed);
        s.recording_overflow_events = recording_overflow_.load(std::memory_order_relaxed);
        s.recording_integrity_compromised = recording_compromised_.load(std::memory_order_acquire);

        s.packet_parse_errors = parse_errors_.load(std::memory_order_relaxed);
        s.packet_size_errors = size_errors_.load(std::memory_order_relaxed);
        s.sequence_discontinuities = seq_discontinuities_.load(std::memory_order_relaxed);

        s.last_processing_duration_us = last_processing_us_.load(std::memory_order_relaxed);
        s.last_pipeline_latency_us = last_latency_us_.load(std::memory_order_relaxed);
        return s;
    }

private:
    static void update_max(std::atomic<uint64_t>& target, uint64_t value) noexcept {
        uint64_t prev = target.load(std::memory_order_relaxed);
        while (value > prev && !target.compare_exchange_weak(prev, value, std::memory_order_relaxed)) {}
    }

    std::atomic<uint64_t> preview_occupancy_{0};
    std::atomic<uint64_t> preview_high_water_{0};
    std::atomic<uint64_t> preview_queued_{0};
    std::atomic<uint64_t> preview_processed_{0};
    std::atomic<uint64_t> preview_stale_discarded_{0};
    std::atomic<uint64_t> preview_processing_drops_{0};

    std::atomic<uint64_t> recording_occupancy_{0};
    std::atomic<uint64_t> recording_high_water_{0};
    std::atomic<uint64_t> recording_queued_{0};
    std::atomic<uint64_t> recording_written_{0};
    std::atomic<uint64_t> recording_backpressure_{0};
    std::atomic<uint64_t> recording_overflow_{0};
    std::atomic<bool> recording_compromised_{false};

    std::atomic<uint64_t> parse_errors_{0};
    std::atomic<uint64_t> size_errors_{0};
    std::atomic<uint64_t> seq_discontinuities_{0};

    std::atomic<uint64_t> last_processing_us_{0};
    std::atomic<uint64_t> last_latency_us_{0};
};

} // namespace lightcam::media
