#pragma once

#include "diagnostics_types.hpp"

#include <vector>

namespace lightcam::diagnostics {

// Strictly read-only DXGI + D3D11 Video hardware decoder and monitor capability probe.
std::vector<GpuAdapterInfo> probe_windows_gpus_and_d3d11();

} // namespace lightcam::diagnostics
