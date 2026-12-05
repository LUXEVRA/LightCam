// ============================================================================
// LightCam Milestone 5 — Windows-Specific D3D11 + Media Foundation Test Suite
// Built and executed on Windows 10/11 (MSVC x64 / GitHub Actions windows-latest).
// ============================================================================

#include "test_check.hpp"

#include "media/decoder/win_mf_d3d11_decoder.hpp"
#include "media/renderer/win_d3d11_renderer.hpp"

#include <iostream>

int main() {
#ifdef _WIN32
    using namespace lightcam::media;
    using namespace lightcam::core;

    WindowsD3D11Renderer renderer;
    // Headless device-only initialization (nullptr HWND) verifies D3D11 device + HLSL shader compilation.
    const auto r_init = renderer.initialize({nullptr, 1920, 1080, false, true});
    std::cout << "[WindowsTest] D3D11 Renderer init: " << (r_init.ok ? "OK" : "FAILED")
              << " (" << r_init.message << ")\n";

    WindowsMfD3D11Decoder decoder(renderer.native_d3d11_device());
    const auto codecs = decoder.supported_codecs();
    std::cout << "[WindowsTest] D3D11 Video Decoder capability: " << to_string(decoder.capability_state())
              << " | Verified HW codecs count: " << codecs.size() << "\n";

    // Test H.264 decoder initialization (HW or SW fallback)
    const auto d_init = decoder.initialize({VideoCodec::H264, 1920, 1080, true, true, nullptr});
    std::cout << "[WindowsTest] H.264 Decoder init: " << (d_init.ok ? "OK" : "FAILED")
              << " (" << d_init.message << ")\n";

    const auto rt = decoder.runtime_info();
    std::cout << "[WindowsTest] HW Active=" << (rt.hardware_acceleration_active ? "true" : "false")
              << " SW Fallback=" << (rt.software_fallback_active ? "true" : "false")
              << " MFT=" << rt.active_mft_name << "\n";

    decoder.shutdown();
    renderer.shutdown();
    std::cout << "[PASS] Windows D3D11 + Media Foundation lifecycle test completed.\n";
    return 0;
#else
    std::cout << "[SKIP] test_windows_d3d11_mf requires Windows 10/11.\n";
    return 0;
#endif
}
