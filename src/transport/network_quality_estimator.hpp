#pragma once

#include "quality_engine/abr_controller.hpp"

#include <cstdint>
#include <string>

namespace lightcam::transport {

enum class MeasurementOrigin {
    RealTransport,
    SimulatedUnitTest
};

inline std::string to_string(MeasurementOrigin o) {
    return o == MeasurementOrigin::RealTransport ? "RealTransport" : "SimulatedUnitTest";
}

enum class BandwidthTrend {
    Improving,
    Stable,
    Degrading
};

inline std::string to_string(BandwidthTrend t) {
    switch (t) {
        case BandwidthTrend::Improving: return "Improving";
        case BandwidthTrend::Stable:    return "Stable";
        case BandwidthTrend::Degrading: return "Degrading";
    }
    return "Stable";
}

struct NetworkObservation {
    uint64_t timestamp_ms = 0;
    double rtt_ms = 0.0;
    uint64_t bytes_transferred = 0;
    uint64_t interval_ms = 0;
    uint64_t packets_expected = 0;
    uint64_t packets_lost = 0;
    uint32_t send_queue_depth = 0;
    MeasurementOrigin origin = MeasurementOrigin::RealTransport;
};

struct NetworkQualityReport {
    MeasurementOrigin origin = MeasurementOrigin::RealTransport;
    uint64_t sample_count = 0;
    uint64_t invalid_samples_rejected = 0;
    double smoothed_rtt_ms = 0.0;
    double jitter_ms = 0.0;
    double smoothed_throughput_mbps = 0.0;
    double packet_loss_percent = 0.0;
    double stability_score = 1.0; // [0.0, 1.0]
    BandwidthTrend trend = BandwidthTrend::Stable;
    uint32_t last_send_queue_depth = 0;
    uint64_t last_timestamp_ms = 0;

    quality::BandwidthSample to_abr_sample() const noexcept;
};

// LightCam.Transport.NetworkQualityEstimator:
// EWMA-smoothed RTT, throughput, jitter, loss, stability, and trend estimator.
// Rejects invalid/non-finite observations before they can poison ABR decisions.
class NetworkQualityEstimator {
public:
    explicit NetworkQualityEstimator(double ewma_alpha = 0.25);

    // Returns false and increments invalid_samples_rejected if observation is invalid/non-finite.
    bool ingest(const NetworkObservation& obs);
    NetworkQualityReport report() const noexcept { return report_; }
    void reset() noexcept;

private:
    double alpha_;
    double prev_rtt_ms_ = 0.0;
    double prev_throughput_mbps_ = 0.0;
    NetworkQualityReport report_;
};

} // namespace lightcam::transport
