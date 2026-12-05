#pragma once

#include "core/quality_profile.hpp"

#include <cstdint>
#include <string>

namespace lightcam::quality {

enum class AbrPolicy {
    QualityFirst,
    Balanced,
    SmoothnessFirst,
    Manual
};

inline std::string to_string(AbrPolicy p) {
    switch (p) {
        case AbrPolicy::QualityFirst:    return "Quality First";
        case AbrPolicy::Balanced:        return "Balanced";
        case AbrPolicy::SmoothnessFirst: return "Smoothness First";
        case AbrPolicy::Manual:          return "Manual";
    }
    return "Balanced";
}

struct BandwidthSample {
    uint64_t timestamp_ms = 0;
    double measured_throughput_mbps = 0.0;
    double measured_rtt_ms = 0.0;
    double packet_loss_percent = 0.0;
    uint32_t send_queue_depth = 0;
};

struct AbrConfig {
    AbrPolicy policy = AbrPolicy::Balanced;
    double target_bitrate_mbps = 20.0;
    double min_bitrate_mbps = 6.0;
    double max_bitrate_mbps = 40.0;
    uint32_t target_fps = 60;
    core::Resolution target_resolution{1920, 1080};
    uint64_t downgrade_cooldown_ms = 3000; // Hysteresis against oscillation
    uint64_t upgrade_cooldown_ms = 6000;
};

struct AbrAction {
    bool changed = false;
    bool bandwidth_bottleneck_detected = false;
    double new_bitrate_mbps = 0.0;
    uint32_t new_fps = 0;
    core::Resolution new_resolution{0, 0};
    bool quality_reduced = false;
    std::string notification; // Shown to user when quality changes or warning occurs
};

class AdaptiveBitrateController {
public:
    explicit AdaptiveBitrateController(const AbrConfig& config);

    AbrAction evaluate(const BandwidthSample& sample);

    double current_bitrate_mbps() const { return current_bitrate_mbps_; }
    uint32_t current_fps() const { return current_fps_; }
    core::Resolution current_resolution() const { return current_resolution_; }
    AbrPolicy policy() const { return config_.policy; }

private:
    AbrConfig config_;
    double current_bitrate_mbps_;
    uint32_t current_fps_;
    core::Resolution current_resolution_;
    uint64_t last_change_ms_ = 0;
    uint32_t sustained_congestion_ticks_ = 0;
    uint32_t sustained_headroom_ticks_ = 0;
};

} // namespace lightcam::quality
