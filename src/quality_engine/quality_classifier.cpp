#include "quality_classifier.hpp"

namespace lightcam::quality {

ClassificationDetail classify_resolution(
    const core::Resolution& target_resolution,
    const core::Resolution& android_physical_display,
    bool pipeline_supports_resolution,
    const std::string& unsupported_reason) {
    const auto r = core::classify_resolution_core(
        target_resolution, android_physical_display, pipeline_supports_resolution, unsupported_reason);
    return {r.classification, r.explanation};
}

} // namespace lightcam::quality
