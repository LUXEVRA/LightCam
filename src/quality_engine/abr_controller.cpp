#include "abr_controller.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lightcam::quality {
namespace {

std::string fmt_mbps(double v) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << v << " Mbps";
    return oss.str();
}

bool is_valid_sample(const BandwidthSample& s) noexcept {
    if (!std::isfinite(s.measured_throughput_mbps) || s.measured_throughput_mbps < 0.0) return false;
    if (!std::isfinite(s.measured_rtt_ms) || s.measured_rtt_ms < 0.0) return false;
    if (!std::isfinite(s.packet_loss_percent) || s.packet_loss_percent < 0.0 || s.packet_loss_percent > 100.0) return false;
    return true;
}

} // namespace

AdaptiveBitrateController::AdaptiveBitrateController(const AbrConfig& config)
    : config_(config),
      current_bitrate_mbps_(std::clamp(config.target_bitrate_mbps, config.min_bitrate_mbps, config.max_bitrate_mbps)),
      current_fps_(config.target_fps),
      current_resolution_(config.target_resolution) {}

AbrAction AdaptiveBitrateController::evaluate(const BandwidthSample& sample) {
    AbrAction act;
    act.new_bitrate_mbps = current_bitrate_mbps_;
    act.new_fps = current_fps_;
    act.new_resolution = current_resolution_;

    // Hardening Fix #8: Reject NaN, Inf, or out-of-range measurements before mutating ABR state.
    if (!is_valid_sample(sample)) {
        act.notification = "Ignored invalid or non-finite network measurement sample.";
        return act;
    }

    const bool throughput_low = (sample.measured_throughput_mbps > 0.0) &&
                                (sample.measured_throughput_mbps < current_bitrate_mbps_ * 1.15);
    const bool rtt_or_loss_high = (sample.measured_rtt_ms > 60.0) ||
                                  (sample.packet_loss_percent > 1.0) ||
                                  (sample.send_queue_depth >= 4);
    const bool congested = throughput_low || rtt_or_loss_high;
    act.bandwidth_bottleneck_detected = congested;

    if (config_.policy == AbrPolicy::Manual) {
        if (congested) {
            act.notification = "Manual Policy Warning: Bandwidth congestion detected (" +
                               fmt_mbps(sample.measured_throughput_mbps) +
                               "); manual settings were NOT altered.";
        }
        return act;
    }

    if (congested) {
        ++sustained_congestion_ticks_;
        sustained_headroom_ticks_ = 0;

        const bool cooldown_ok = (last_change_ms_ == 0) ||
                                 (sample.timestamp_ms >= last_change_ms_ + config_.downgrade_cooldown_ms);
        if (!cooldown_ok) {
            return act;
        }

        const double target_safe = (sample.measured_throughput_mbps > 0.0)
            ? sample.measured_throughput_mbps * 0.80
            : current_bitrate_mbps_ * 0.80;
        const double next_bitrate = std::clamp(
            std::round(std::min(current_bitrate_mbps_ * 0.85, target_safe) * 10.0) / 10.0,
            config_.min_bitrate_mbps,
            config_.max_bitrate_mbps
        );

        if (next_bitrate + 0.2 < current_bitrate_mbps_) {
            const double prev = current_bitrate_mbps_;
            current_bitrate_mbps_ = next_bitrate;
            last_change_ms_ = sample.timestamp_ms;
            act.changed = true;
            act.quality_reduced = true;
            act.new_bitrate_mbps = current_bitrate_mbps_;
            act.notification = "Bitrate reduced from " + fmt_mbps(prev) + " to " + fmt_mbps(current_bitrate_mbps_) +
                               " (" + to_string(config_.policy) + "): bandwidth congestion detected (" +
                               fmt_mbps(sample.measured_throughput_mbps) + ").";
            return act;
        }

        if (config_.policy == AbrPolicy::QualityFirst) {
            act.notification = "Quality First Policy: Bitrate reached floor (" + fmt_mbps(current_bitrate_mbps_) +
                               "); resolution and FPS preserved per policy despite bandwidth drop.";
            return act;
        }

        const uint32_t step_threshold = (config_.policy == AbrPolicy::SmoothnessFirst) ? 1U : 3U;
        if (sustained_congestion_ticks_ >= step_threshold && current_fps_ > 30) {
            const uint32_t prev_fps = current_fps_;
            current_fps_ = 30;
            last_change_ms_ = sample.timestamp_ms;
            act.changed = true;
            act.quality_reduced = true;
            act.new_fps = current_fps_;
            act.notification = "FPS reduced from " + std::to_string(prev_fps) + " to " + std::to_string(current_fps_) +
                               " (" + to_string(config_.policy) + "): sustained bandwidth congestion below bitrate floor.";
            return act;
        }
        return act;
    }

    sustained_congestion_ticks_ = 0;
    const bool has_headroom = (sample.measured_throughput_mbps >= current_bitrate_mbps_ * 1.40) &&
                              (sample.measured_rtt_ms < 30.0) &&
                              (sample.packet_loss_percent < 0.2);
    if (!has_headroom) {
        return act;
    }

    ++sustained_headroom_ticks_;
    const bool upgrade_ok = (last_change_ms_ == 0) ||
                            (sample.timestamp_ms >= last_change_ms_ + config_.upgrade_cooldown_ms);
    if (!upgrade_ok || sustained_headroom_ticks_ < 2) {
        return act;
    }

    if (current_fps_ < config_.target_fps) {
        current_fps_ = config_.target_fps;
        last_change_ms_ = sample.timestamp_ms;
        act.changed = true;
        act.new_fps = current_fps_;
        act.notification = "FPS restored to " + std::to_string(current_fps_) +
                           " (" + to_string(config_.policy) + "): transport bandwidth recovered.";
        return act;
    }

    if (current_bitrate_mbps_ + 0.5 < config_.target_bitrate_mbps) {
        const double prev = current_bitrate_mbps_;
        current_bitrate_mbps_ = std::min(
            config_.target_bitrate_mbps,
            std::round((current_bitrate_mbps_ * 1.15) * 10.0) / 10.0
        );
        last_change_ms_ = sample.timestamp_ms;
        act.changed = true;
        act.new_bitrate_mbps = current_bitrate_mbps_;
        act.notification = "Bitrate increased from " + fmt_mbps(prev) + " to " + fmt_mbps(current_bitrate_mbps_) +
                           " (" + to_string(config_.policy) + "): stable bandwidth headroom measured.";
    }
    return act;
}

} // namespace lightcam::quality
