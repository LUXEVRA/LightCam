#pragma once

#include "diagnostics_types.hpp"

#include <vector>

namespace lightcam::diagnostics {

// Strictly read-only Media Foundation hardware MFT enumeration per GPU adapter LUID.
void probe_media_foundation_codecs(std::vector<GpuAdapterInfo>& gpus);

} // namespace lightcam::diagnostics
