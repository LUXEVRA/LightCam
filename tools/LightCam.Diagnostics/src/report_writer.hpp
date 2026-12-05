#pragma once

#include "diagnostics_types.hpp"

#include <string>
#include <vector>

namespace lightcam::diagnostics {

// Evaluates the 6 core LightCam quality profiles (1080p/1440p/4K @ 30/60 FPS)
// without assuming support or fabricating performance results.
std::vector<ProfileAssessment> build_profile_matrix(const HardwareAuditReport& report);

// Serializes the full report to RFC-8259 compliant JSON.
std::string render_hardware_report_json(const HardwareAuditReport& report);

// Renders a human-readable Markdown compatibility document.
std::string render_hardware_compatibility_markdown(const HardwareAuditReport& report);

} // namespace lightcam::diagnostics
