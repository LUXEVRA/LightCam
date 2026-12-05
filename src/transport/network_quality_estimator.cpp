#include "network_quality_estimator.hpp"

#include <algorithm>
#include <cmath>

namespace lightcam::transport {

quality::BandwidthSample NetworkQualityReport::to_abr_sample() const noexcept {
    quality::BandwidthSample s;
    s.timestamp_ms = last_timestamp_ms;
    s.measured_throughput_mbps = smoothed_throughput_mbps;
    s.measured_rtt_ms = smoothed_rtt_ms;
    s.packet_loss_percent = packet_loss_percent;
    s.send_queue_depth = last_send_queue_depth;
    return s;
}

NetworkQualityEstimator::NetworkQualityEstimator(double ewma_alpha)
    : alpha_(std::isfinite(ewma_alpha) ? std::clamp(ewma_alpha, 0.05, 0.80) : 0.25) {}

bool NetworkQualityEstimator::ingest(const NetworkObservation& obs) {
    // Hardening Fix #8: Reject non-finite, negative, or contradictory observations.
    if (!std::isfinite(obs.rtt_ms) || obs.rtt_ms < 0.0 || obs.rtt_ms > 60000.0) {
        ++report_.invalid_samples_rejected;
        return false;
    }
    if (obs.bytes_transferred > 0 && obs.interval_ms == 0) {
        ++report_.invalid_samples_rejected;
        return false;
    }
    if (obs.packets_lost > obs.packets_expected) {
        ++report_.invalid_samples_rejected;
        return false;
    }

    const double instant_mbps = (obs.interval_ms > 0)
        ? (static_cast<double>(obs.bytes_transferred) * 8.0) / (static_cast<double>(obs.interval_ms) * 1000.0)
        : 0.0;
    if (!std::isfinite(instant_mbps) || instant_mbps < 0.0) {
        ++report_.invalid_samples_rejected;
        return false;
    }

    const double instant_loss_pct = (obs.packets_expected > 0)
        ? std::clamp(100.0 * static_cast<double>(obs.packets_lost) / static_cast<double>(obs.packets_expected), 0.0, 100.0)
        : 0.0;

    report_.origin = obs.origin;
    report_.last_timestamp_ms = obs.timestamp_ms;
    report_.last_send_queue_depth = obs.send_queue_depth;

    if (report_.sample_count == 0) {
        report_.smoothed_rtt_ms = obs.rtt_ms;
        report_.jitter_ms = 0.0;
        report_.smoothed_throughput_mbps = instant_mbps;
        report_.packet_loss_percent = instant_loss_pct;
        report_.trend = BandwidthTrend::Stable;
    } else {
        const double rtt_diff = std::abs(obs.rtt_ms - prev_rtt_ms_);
        report_.jitter_ms = (1.0 - alpha_) * report_.jitter_ms + alpha_ * rtt_diff;
        report_.smoothed_rtt_ms = (1.0 - alpha_) * report_.smoothed_rtt_ms + alpha_ * obs.rtt_ms;

        const double old_bw = report_.smoothed_throughput_mbps;
        report_.smoothed_throughput_mbps = (1.0 - alpha_) * old_bw + alpha_ * instant_mbps;
        report_.packet_loss_percent = (1.0 - alpha_) * report_.packet_loss_percent + alpha_ * instant_loss_pct;

        if (old_bw > 0.1) {
            const double delta_ratio = (report_.smoothed_throughput_mbps - old_bw) / old_bw;
            if (delta_ratio > 0.05) {
                report_.trend = BandwidthTrend::Improving;
            } else if (delta_ratio < -0.05) {
                report_.trend = BandwidthTrend::Degrading;
            } else {
                report_.trend = BandwidthTrend::Stable;
            }
        }
    }

    prev_rtt_ms_ = obs.rtt_ms;
    prev_throughput_mbps_ = instant_mbps;
    ++report_.sample_count;

    const double loss_penalty = std::min(0.6, report_.packet_loss_percent * 0.10);
    const double jitter_penalty = std::min(0.25, report_.jitter_ms / 100.0);
    const double rtt_penalty = std::min(0.15, std::max(0.0, (report_.smoothed_rtt_ms - 30.0) / 300.0));
    report_.stability_score = std::clamp(1.0 - loss_penalty - jitter_penalty - rtt_penalty, 0.0, 1.0);
    return true;
}

void NetworkQualityEstimator::reset() noexcept {
    prev_rtt_ms_ = 0.0;
    prev_throughput_mbps_ = 0.0;
    report_ = NetworkQualityReport{};
}

} // namespace lightcam::transport
