#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace lightcam::core {

struct StageDropCounters {
    uint64_t capture_dropped = 0;
    uint64_t encode_dropped = 0;
    uint64_t transport_dropped = 0;
    uint64_t decode_dropped = 0;
    uint64_t render_dropped = 0;

    uint64_t total_processing_drops() const {
        return capture_dropped + encode_dropped + transport_dropped + decode_dropped + render_dropped;
    }
};

struct LatencyBreakdownMs {
    double encode_ms = 0.0;
    double transport_ms = 0.0;
    double decode_ms = 0.0;
    double render_ms = 0.0;

    double total_end_to_end_ms() const {
        return encode_ms + transport_ms + decode_ms + render_ms;
    }
};

struct FramePerformanceSnapshot {
    uint64_t frames_captured = 0;
    uint64_t frames_encoded = 0;
    uint64_t frames_transmitted = 0;
    uint64_t frames_decoded = 0;
    uint64_t frames_rendered = 0;

    // Strictly separated: unintended failures vs. intentional low-latency stale discards.
    StageDropCounters processing_drops;
    uint64_t stale_frames_discarded = 0;

    double average_fps = 0.0;
    double min_fps_1pct = 0.0;
    double frame_time_jitter_ms = 0.0; // Mean absolute deviation from target or median interval
    double frame_time_p95_ms = 0.0;

    LatencyBreakdownMs latency;
    double processing_drop_rate_percent = 0.0;
    double stale_discard_rate_percent = 0.0;
};

class FrameTelemetryTracker {
public:
    explicit FrameTelemetryTracker(size_t max_window_samples = 600);

    void record_captured(uint64_t count = 1);
    void record_encoded(uint64_t count = 1);
    void record_transmitted(uint64_t count = 1);
    void record_decoded(uint64_t count = 1);
    void record_rendered(double frame_interval_ms, const LatencyBreakdownMs& latency);

    void record_capture_drop(uint64_t count = 1);
    void record_encode_drop(uint64_t count = 1);
    void record_transport_drop(uint64_t count = 1);
    void record_decode_drop(uint64_t count = 1);
    void record_render_drop(uint64_t count = 1);

    // Deliberate stale-frame discard in LOW LATENCY mode (tracked separately from failures).
    void record_stale_discard(uint64_t count = 1);

    FramePerformanceSnapshot snapshot() const;
    void reset();

private:
    size_t max_window_samples_;
    uint64_t captured_ = 0;
    uint64_t encoded_ = 0;
    uint64_t transmitted_ = 0;
    uint64_t decoded_ = 0;
    uint64_t rendered_ = 0;
    StageDropCounters drops_;
    uint64_t stale_discarded_ = 0;

    std::vector<double> frame_intervals_ms_;
    std::vector<LatencyBreakdownMs> latency_samples_;
};

} // namespace lightcam::core
