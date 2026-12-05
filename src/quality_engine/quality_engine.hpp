#pragma once

#include "core/hardware_capabilities.hpp"
#include "core/quality_profile.hpp"
#include "quality_classifier.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lightcam::quality {

enum class OptimizationMode {
    AutoQuality,
    AutoPerformance,
    UltraQuality,
    LowLatency,
    Custom
};

inline std::string to_string(OptimizationMode mode) {
    switch (mode) {
        case OptimizationMode::AutoQuality:     return "AUTO QUALITY";
        case OptimizationMode::AutoPerformance: return "AUTO PERFORMANCE";
        case OptimizationMode::UltraQuality:    return "ULTRA QUALITY";
        case OptimizationMode::LowLatency:      return "LOW LATENCY";
        case OptimizationMode::Custom:          return "CUSTOM";
    }
    return "AUTO QUALITY";
}

struct ManualSettings {
    core::QualityProfile profile;
    core::VideoCodec codec = core::VideoCodec::H264;
    double bitrate_mbps = 16.0;
    uint32_t max_queue_depth = 2;
    bool allow_stale_frame_discard = false;
};

struct QualityRequest {
    OptimizationMode mode = OptimizationMode::AutoQuality;
    core::Orientation orientation = core::Orientation::Landscape;
    bool allow_upscaling = false;
    bool require_verified_hardware = false;
    std::optional<ManualSettings> manual_settings; // Required when mode == Custom
};

struct QualityDecision {
    bool valid = false;
    OptimizationMode mode = OptimizationMode::AutoQuality;
    core::QualityProfile selected_profile;
    core::VideoCodec selected_codec = core::VideoCodec::H264;
    core::ColorSpace color_space = core::ColorSpace::BT709;
    double recommended_bitrate_mbps = 0.0;
    uint32_t target_queue_depth = 2;
    bool allow_stale_frame_discard = false;
    bool using_hardware_decode = false;
    bool using_hardware_encode = false;

    core::ResolutionClassification resolution_classification = core::ResolutionClassification::Unsupported;
    core::CapabilityState confidence_state = core::CapabilityState::NotTested;

    std::string primary_bottleneck;
    std::string explanation;
    std::vector<std::string> warnings;
};

struct ProfileEvaluation {
    core::QualityProfile profile;
    bool supported_end_to_end = false;
    core::ResolutionClassification classification = core::ResolutionClassification::Unsupported;
    core::VideoCodec best_codec = core::VideoCodec::H264;
    core::CapabilityState confidence_state = core::CapabilityState::NotTested;
    double recommended_bitrate_mbps = 0.0;
    std::string limiting_stage;
    std::string explanation;
};

class IntelligentQualityEngine {
public:
    // Evaluates all 6 required profiles (plus optional native profile) against actual pipeline capabilities.
    std::vector<ProfileEvaluation> evaluate_profiles(
        const core::PipelineCapabilities& caps,
        core::Orientation orientation = core::Orientation::Landscape,
        bool require_verified_hardware = false) const;

    // Produces the recommended configuration for the requested optimization mode.
    // In CUSTOM mode, manual settings are strictly preserved and never mutated without permission.
    QualityDecision decide(
        const core::PipelineCapabilities& caps,
        const QualityRequest& request) const;

    // Recommends target bitrate (Mbps) based on resolution, FPS, codec, mode, and transport headroom.
    static double recommend_bitrate_mbps(
        const core::Resolution& res,
        uint32_t fps,
        core::VideoCodec codec,
        OptimizationMode mode,
        double available_bandwidth_mbps = 0.0);
};

} // namespace lightcam::quality
