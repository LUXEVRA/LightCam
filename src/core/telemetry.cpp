#include "telemetry.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace lightcam::core {

FrameTelemetryTracker::FrameTelemetryTracker(size_t max_window_samples)
    : max_window_samples_(max_window_samples > 0 ? max_window_samples : 600) {
    frame_intervals_ms_.reserve(max_window_samples_);
    latency_samples_.reserve(max_window_samples_);
}

void FrameTelemetryTracker::record_captured(uint64_t count) { captured_ += count; }
void FrameTelemetryTracker::record_encoded(uint64_t count) { encoded_ += count; }
void FrameTelemetryTracker::record_transmitted(uint64_t count) { transmitted_ += count; }
void FrameTelemetryTracker::record_decoded(uint64_t count) { decoded_ += count; }

void FrameTelemetryTracker::record_rendered(double frame_interval_ms, const LatencyBreakdownMs& latency) {
    ++rendered_;
    if (frame_interval_ms > 0.0) {
        if (frame_intervals_ms_.size() >= max_window_samples_) {
            frame_intervals_ms_.erase(frame_intervals_ms_.begin());
        }
        frame_intervals_ms_.push_back(frame_interval_ms);
    }
    if (latency_samples_.size() >= max_window_samples_) {
        latency_samples_.erase(latency_samples_.begin());
    }
    latency_samples_.push_back(latency);
}

void FrameTelemetryTracker::record_capture_drop(uint64_t count) { drops_.capture_dropped += count; }
void FrameTelemetryTracker::record_encode_drop(uint64_t count) { drops_.encode_dropped += count; }
void FrameTelemetryTracker::record_transport_drop(uint64_t count) { drops_.transport_dropped += count; }
void FrameTelemetryTracker::record_decode_drop(uint64_t count) { drops_.decode_dropped += count; }
void FrameTelemetryTracker::record_render_drop(uint64_t count) { drops_.render_dropped += count; }
void FrameTelemetryTracker::record_stale_discard(uint64_t count) { stale_discarded_ += count; }

FramePerformanceSnapshot FrameTelemetryTracker::snapshot() const {
    FramePerformanceSnapshot snap;
    snap.frames_captured = captured_;
    snap.frames_encoded = encoded_;
    snap.frames_transmitted = transmitted_;
    snap.frames_decoded = decoded_;
    snap.frames_rendered = rendered_;
    snap.processing_drops = drops_;
    snap.stale_frames_discarded = stale_discarded_;

    const uint64_t total_accounted = rendered_ + drops_.total_processing_drops() + stale_discarded_;
    if (total_accounted > 0) {
        snap.processing_drop_rate_percent =
            100.0 * static_cast<double>(drops_.total_processing_drops()) / static_cast<double>(total_accounted);
        snap.stale_discard_rate_percent =
            100.0 * static_cast<double>(stale_discarded_) / static_cast<double>(total_accounted);
    }

    if (!frame_intervals_ms_.empty()) {
        const double sum = std::accumulate(frame_intervals_ms_.begin(), frame_intervals_ms_.end(), 0.0);
        const double mean_ms = sum / static_cast<double>(frame_intervals_ms_.size());
        if (mean_ms > 0.0) {
            snap.average_fps = 1000.0 / mean_ms;
        }

        std::vector<double> sorted = frame_intervals_ms_;
        std::sort(sorted.begin(), sorted.end());

        const size_t p95_idx = std::min(sorted.size() - 1, static_cast<size_t>(std::ceil(0.95 * static_cast<double>(sorted.size()))) - 1);
        snap.frame_time_p95_ms = sorted[p95_idx];

        const size_t p99_idx = std::min(sorted.size() - 1, static_cast<size_t>(std::ceil(0.99 * static_cast<double>(sorted.size()))) - 1);
        if (sorted[p99_idx] > 0.0) {
            snap.min_fps_1pct = 1000.0 / sorted[p99_idx];
        }

        double jitter_sum = 0.0;
        for (double v : frame_intervals_ms_) {
            jitter_sum += std::abs(v - mean_ms);
        }
        snap.frame_time_jitter_ms = jitter_sum / static_cast<double>(frame_intervals_ms_.size());
    }

    if (!latency_samples_.empty()) {
        const double n = static_cast<double>(latency_samples_.size());
        for (const auto& l : latency_samples_) {
            snap.latency.encode_ms += l.encode_ms;
            snap.latency.transport_ms += l.transport_ms;
            snap.latency.decode_ms += l.decode_ms;
            snap.latency.render_ms += l.render_ms;
        }
        snap.latency.encode_ms /= n;
        snap.latency.transport_ms /= n;
        snap.latency.decode_ms /= n;
        snap.latency.render_ms /= n;
    }

    return snap;
}

void FrameTelemetryTracker::reset() {
    captured_ = 0;
    encoded_ = 0;
    transmitted_ = 0;
    decoded_ = 0;
    rendered_ = 0;
    drops_ = {};
    stale_discarded_ = 0;
    frame_intervals_ms_.clear();
    latency_samples_.clear();
}

} // namespace lightcam::core
