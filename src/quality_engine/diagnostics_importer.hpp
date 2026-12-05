#pragma once

#include "core/hardware_capabilities.hpp"

#include <string>

namespace lightcam::quality {

struct DiagnosticsImportResult {
    bool ok = false;
    core::PipelineCapabilities capabilities;
    std::string error_message;
};

// Consumes hardware_report.json produced by Milestone 1 LightCam.Diagnostics.
// Strictly preserves DETECTED, VERIFIED, UNAVAILABLE, and NOT TESTED states
// without ever promoting NOT TESTED to VERIFIED.
DiagnosticsImportResult import_diagnostics_report_json(const std::string& json_text);

} // namespace lightcam::quality
