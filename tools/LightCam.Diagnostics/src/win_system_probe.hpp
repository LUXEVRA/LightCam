#pragma once

#include "diagnostics_types.hpp"

namespace lightcam::diagnostics {

// Strictly read-only query of Windows OS version, CPU topology, and RAM.
WindowsSystemInfo probe_windows_system();

} // namespace lightcam::diagnostics
