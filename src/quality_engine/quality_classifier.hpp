#pragma once

#include "core/hardware_capabilities.hpp"
#include "core/quality_profile.hpp"

#include <string>

namespace lightcam::quality {

struct ClassificationDetail {
    core::ResolutionClassification classification = core::ResolutionClassification::Unsupported;
    std::string explanation;
};

// Classifies a target resolution honestly against the phone's physical display
// and end-to-end hardware feasibility. Never calls upscaled 4K "Native".
ClassificationDetail classify_resolution(
    const core::Resolution& target_resolution,
    const core::Resolution& android_physical_display,
    bool pipeline_supports_resolution,
    const std::string& unsupported_reason = {});

} // namespace lightcam::quality
