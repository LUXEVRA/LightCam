// ============================================================================
// LightCam Milestone 2 — Unit Test Suite (SIMULATED HARDWARE FIXTURES ONLY)
// NOTE: All hardware objects below are deterministic unit-test fixtures used
// to validate decision logic. They are NOT real hardware benchmark results.
// ============================================================================

#include "core/capability_state.hpp"
#include "core/hardware_capabilities.hpp"
#include "core/quality_profile.hpp"
#include "core/session_state.hpp"
#include "core/telemetry.hpp"
#include "quality_engine/abr_controller.hpp"
#include "quality_engine/diagnostics_importer.hpp"
#include "quality_engine/quality_classifier.hpp"
#include "quality_engine/quality_engine.hpp"

#include "test_check.hpp"
#include <cmath>
#include <iostream>
#include <string>

using namespace lightcam::core;
using namespace lightcam::quality;

namespace {

// Simulated Fixture A: Legacy entry PC (GT 710-class H.264-only HW decode) + 1080p phone
PipelineCapabilities make_simulated_legacy_pc_fixture() {
    PipelineCapabilities caps;
    caps.android_device.manufacturer = "SimulatedPhone";
    caps.android_device.model = "Sim-1080p-5G";
    caps.android_device.physical_display = {1080, 2340};
    caps.android_device.supported_refresh_rates = {60, 90};
    caps.android_device.capture_state = CapabilityState::Verified;
    caps.android_device.max_capture_resolution = {1080, 2340};
    caps.android_device.encoders = {
        CodecCapability{VideoCodec::H264, CapabilityState::Verified, CapabilityState::Unavailable, 3840, 2160, 60, 60000000, true, false, "sim.hw.h264"},
        CodecCapability{VideoCodec::HEVC, CapabilityState::Verified, CapabilityState::Unavailable, 3840, 2160, 30, 50000000, false, false, "sim.hw.hevc"}
    };

    caps.windows_decode.gpu_name = "Simulated Legacy GPU (H.264 HW Only)";
    caps.windows_decode.gpu_vram_mb = 2048;
    caps.windows_decode.probe_state = CapabilityState::Verified;
    caps.windows_decode.decoders = {
        CodecCapability{VideoCodec::H264, CapabilityState::Verified, CapabilityState::Detected, 2560, 1440, 60, 0, true, false, "sim.d3d11.h264"},
        CodecCapability{VideoCodec::HEVC, CapabilityState::Unavailable, CapabilityState::Unavailable, 0, 0, 0, 0, false, false, "none"},
        CodecCapability{VideoCodec::AV1,  CapabilityState::Unavailable, CapabilityState::Unavailable, 0, 0, 0, 0, false, false, "none"}
    };

    caps.windows_render.d3d11_state = CapabilityState::Verified;
    caps.windows_render.max_monitor_resolution = {1920, 1080};
    caps.windows_render.max_monitor_refresh_hz = 60;
    caps.windows_render.supports_nv12_shader_path = true;

    caps.transport.kind = TransportKind::UsbAdb;
    caps.transport.link_state = CapabilityState::Verified;
    caps.transport.measured_bandwidth_mbps = 180.0;
    return caps;
}

// Simulated Fixture B: High-end creator PC (4K60 HEVC + AV1 HW) + Flagship 4K-capable phone
PipelineCapabilities make_simulated_highend_pc_fixture() {
    PipelineCapabilities caps;
    caps.android_device.manufacturer = "SimulatedFlagship";
    caps.android_device.model = "Sim-4K-Ultra";
    caps.android_device.physical_display = {3840, 2160};
    caps.android_device.supported_refresh_rates = {60, 120};
    caps.android_device.capture_state = CapabilityState::Verified;
    caps.android_device.max_capture_resolution = {3840, 2160};
    caps.android_device.encoders = {
        CodecCapability{VideoCodec::H264, CapabilityState::Verified, CapabilityState::Unavailable, 3840, 2160, 60, 100000000, true, false, "sim.hw.h264"},
        CodecCapability{VideoCodec::HEVC, CapabilityState::Verified, CapabilityState::Unavailable, 3840, 2160, 60, 100000000, true, true,  "sim.hw.hevc"},
        CodecCapability{VideoCodec::AV1,  CapabilityState::Verified, CapabilityState::Unavailable, 3840, 2160, 60, 80000000,  true, true,  "sim.hw.av1"}
    };

    caps.windows_decode.gpu_name = "Simulated High-End GPU (H.264/HEVC/AV1 4K60 HW)";
    caps.windows_decode.gpu_vram_mb = 12288;
    caps.windows_decode.probe_state = CapabilityState::Verified;
    caps.windows_decode.decoders = {
        CodecCapability{VideoCodec::H264, CapabilityState::Verified, CapabilityState::Detected, 3840, 2160, 60, 0, true, false, "sim.d3d11.h264"},
        CodecCapability{VideoCodec::HEVC, CapabilityState::Verified, CapabilityState::Detected, 3840, 2160, 60, 0, true, true,  "sim.d3d11.hevc"},
        CodecCapability{VideoCodec::AV1,  CapabilityState::Verified, CapabilityState::Detected, 3840, 2160, 60, 0, true, true,  "sim.d3d11.av1"}
    };

    caps.windows_render.d3d11_state = CapabilityState::Verified;
    caps.windows_render.max_monitor_resolution = {3840, 2160};
    caps.windows_render.max_monitor_refresh_hz = 120;
    caps.windows_render.supports_nv12_shader_path = true;

    caps.transport.kind = TransportKind::UsbAdb;
    caps.transport.link_state = CapabilityState::Verified;
    caps.transport.measured_bandwidth_mbps = 400.0;
    return caps;
}

void test_01_all_six_profiles_and_orientations() {
    const auto landscape = standard_quality_profiles(Orientation::Landscape);
    LIGHTCAM_CHECK(landscape.size() == 6);
    LIGHTCAM_CHECK(landscape[0].resolution == (Resolution{1920, 1080}) && landscape[0].fps == 30);
    LIGHTCAM_CHECK(landscape[1].resolution == (Resolution{1920, 1080}) && landscape[1].fps == 60);
    LIGHTCAM_CHECK(landscape[2].resolution == (Resolution{2560, 1440}) && landscape[2].fps == 30);
    LIGHTCAM_CHECK(landscape[3].resolution == (Resolution{2560, 1440}) && landscape[3].fps == 60);
    LIGHTCAM_CHECK(landscape[4].resolution == (Resolution{3840, 2160}) && landscape[4].fps == 30);
    LIGHTCAM_CHECK(landscape[5].resolution == (Resolution{3840, 2160}) && landscape[5].fps == 60);

    // Consumer QHD 2K explicitly distinguished from DCI 2K; zero subscription gating
    LIGHTCAM_CHECK(landscape[2].terminology_note.find("DCI 2K (2048x1080)") != std::string::npos);
    for (const auto& p : landscape) {
        LIGHTCAM_CHECK(!p.requires_paid_subscription);
        LIGHTCAM_CHECK(validate_profile(p).valid);
    }

    const auto portrait = standard_quality_profiles(Orientation::Portrait);
    LIGHTCAM_CHECK(portrait[5].resolution == (Resolution{2160, 3840}));
    LIGHTCAM_CHECK(portrait[5].resolution.orientation() == Orientation::Portrait);
}

void test_02_invalid_resolution_and_fps() {
    LIGHTCAM_CHECK(!validate_profile(make_custom_profile(0, 1080, 60)).valid);
    LIGHTCAM_CHECK(!validate_profile(make_custom_profile(1920, 0, 60)).valid);
    LIGHTCAM_CHECK(!validate_profile(make_custom_profile(100, 100, 60)).valid);
    LIGHTCAM_CHECK(!validate_profile(make_custom_profile(1921, 1080, 60), 2).valid);
    LIGHTCAM_CHECK(!validate_profile(make_custom_profile(1920, 1080, 0)).valid);
    LIGHTCAM_CHECK(!validate_profile(make_custom_profile(1920, 1080, 300)).valid);

    QualityProfile paywalled = make_custom_profile(3840, 2160, 60);
    paywalled.requires_paid_subscription = true;
    LIGHTCAM_CHECK(!validate_profile(paywalled).valid);
}

void test_03_upscaling_honesty_classification() {
    const Resolution phone_1080p{1080, 2340};

    // Never call upscaled 4K "Native"
    const auto r_4k = classify_resolution({3840, 2160}, phone_1080p, true);
    LIGHTCAM_CHECK(r_4k.classification == ResolutionClassification::UpscaledNonNativeDetail);
    LIGHTCAM_CHECK(r_4k.explanation.find("Upscaled") != std::string::npos);

    // Exact match in rotated orientation is Native
    const auto r_native = classify_resolution({2340, 1080}, phone_1080p, true);
    LIGHTCAM_CHECK(r_native.classification == ResolutionClassification::Native);

    // Smaller resolution is Downscaled
    const auto r_down = classify_resolution({1920, 1080}, phone_1080p, true);
    LIGHTCAM_CHECK(r_down.classification == ResolutionClassification::Downscaled);

    // Pipeline rejection is Unsupported
    const auto r_unsup = classify_resolution({3840, 2160}, phone_1080p, false, "Decoder lacks 4K");
    LIGHTCAM_CHECK(r_unsup.classification == ResolutionClassification::Unsupported);
}

void test_04_capability_intersection_and_unsupported_codecs() {
    IntelligentQualityEngine engine;

    // Legacy fixture: H.264 HW only up to 1440p; HEVC & AV1 unavailable
    const auto legacy = make_simulated_legacy_pc_fixture();
    const auto evals = engine.evaluate_profiles(legacy, Orientation::Landscape, true);
    LIGHTCAM_CHECK(evals.size() == 7); // 6 standard + 1 native
    LIGHTCAM_CHECK(evals[1].supported_end_to_end && evals[1].best_codec == VideoCodec::H264);
    LIGHTCAM_CHECK(evals[4].supported_end_to_end == false); // 4K30 rejected by 1440p decoder ceiling
    LIGHTCAM_CHECK(evals[5].supported_end_to_end == false); // 4K60 rejected

    // High-end fixture: 4K60 unlocked with HEVC HW, zero artificial 1080p ceiling
    const auto highend = make_simulated_highend_pc_fixture();
    const auto hi_evals = engine.evaluate_profiles(highend, Orientation::Landscape, true);
    LIGHTCAM_CHECK(hi_evals[5].supported_end_to_end == true);
    LIGHTCAM_CHECK(hi_evals[5].best_codec == VideoCodec::HEVC);
    LIGHTCAM_CHECK(hi_evals[5].classification == ResolutionClassification::Native);
}

void test_05_missing_and_not_tested_capabilities() {
    IntelligentQualityEngine engine;
    PipelineCapabilities empty_caps; // All states default to NOT TESTED

    QualityRequest req;
    req.mode = OptimizationMode::AutoQuality;
    req.require_verified_hardware = true;

    const auto dec = engine.decide(empty_caps, req);
    LIGHTCAM_CHECK(!dec.valid);
    LIGHTCAM_CHECK(dec.confidence_state == CapabilityState::NotTested);
    LIGHTCAM_CHECK(!dec.explanation.empty());
    LIGHTCAM_CHECK(!is_usable_capability(CapabilityState::NotTested, false));
    LIGHTCAM_CHECK(!is_usable_capability(CapabilityState::NotTested, true));
}

void test_06_five_optimization_modes_and_custom_preservation() {
    IntelligentQualityEngine engine;
    const auto highend = make_simulated_highend_pc_fixture();

    for (auto mode : {OptimizationMode::AutoQuality, OptimizationMode::AutoPerformance,
                      OptimizationMode::UltraQuality, OptimizationMode::LowLatency}) {
        QualityRequest req;
        req.mode = mode;
        const auto dec = engine.decide(highend, req);
        LIGHTCAM_CHECK(dec.valid);
        LIGHTCAM_CHECK(!dec.explanation.empty());
        if (mode == OptimizationMode::LowLatency) {
            LIGHTCAM_CHECK(dec.target_queue_depth == 1);
            LIGHTCAM_CHECK(dec.allow_stale_frame_discard == true);
        }
        if (mode == OptimizationMode::UltraQuality) {
            LIGHTCAM_CHECK(dec.selected_profile.resolution == (Resolution{3840, 2160}));
            LIGHTCAM_CHECK(dec.selected_profile.fps == 60);
        }
    }

    // CUSTOM mode preservation: even if user requests unsupported HEVC on legacy rig,
    // engine warns but NEVER silently mutates manual settings.
    const auto legacy = make_simulated_legacy_pc_fixture();
    QualityRequest custom_req;
    custom_req.mode = OptimizationMode::Custom;
    ManualSettings manual;
    manual.profile = make_custom_profile(3840, 2160, 60, "User4K");
    manual.codec = VideoCodec::HEVC;
    manual.bitrate_mbps = 55.0;
    custom_req.manual_settings = manual;

    const auto cdec = engine.decide(legacy, custom_req);
    LIGHTCAM_CHECK(cdec.valid);
    LIGHTCAM_CHECK(cdec.selected_profile.resolution == (Resolution{3840, 2160}));
    LIGHTCAM_CHECK(cdec.selected_profile.fps == 60);
    LIGHTCAM_CHECK(cdec.selected_codec == VideoCodec::HEVC);
    LIGHTCAM_CHECK(cdec.recommended_bitrate_mbps == 55.0);
    LIGHTCAM_CHECK(!cdec.warnings.empty());
}

void test_07_abr_policies_and_hysteresis() {
    // 1. Manual policy never modifies bitrate or FPS
    {
        AbrConfig cfg;
        cfg.policy = AbrPolicy::Manual;
        cfg.target_bitrate_mbps = 25.0;
        cfg.target_fps = 60;
        AdaptiveBitrateController abr(cfg);
        const auto act = abr.evaluate({1000, 8.0, 95.0, 3.0, 6});
        LIGHTCAM_CHECK(!act.changed);
        LIGHTCAM_CHECK(act.bandwidth_bottleneck_detected);
        LIGHTCAM_CHECK(abr.current_bitrate_mbps() == 25.0);
        LIGHTCAM_CHECK(abr.current_fps() == 60);
        LIGHTCAM_CHECK(!act.notification.empty());
    }

    // 2. Quality First reduces bitrate to floor but NEVER lowers FPS
    {
        AbrConfig cfg;
        cfg.policy = AbrPolicy::QualityFirst;
        cfg.target_bitrate_mbps = 12.0;
        cfg.min_bitrate_mbps = 10.0;
        cfg.target_fps = 60;
        cfg.downgrade_cooldown_ms = 1000;
        AdaptiveBitrateController abr(cfg);

        const auto a1 = abr.evaluate({1000, 6.0, 80.0, 2.0, 5});
        LIGHTCAM_CHECK(a1.changed && a1.quality_reduced);
        LIGHTCAM_CHECK(abr.current_bitrate_mbps() == 10.0);
        LIGHTCAM_CHECK(abr.current_fps() == 60);

        // Hysteresis blocks immediate second change inside cooldown
        const auto a_cool = abr.evaluate({1200, 5.0, 90.0, 4.0, 6});
        LIGHTCAM_CHECK(!a_cool.changed);

        // Even after cooldown at floor, FPS stays 60 under Quality First
        const auto a2 = abr.evaluate({3000, 5.0, 90.0, 4.0, 6});
        LIGHTCAM_CHECK(!a2.changed);
        LIGHTCAM_CHECK(abr.current_fps() == 60);
    }

    // 3. Smoothness First steps FPS down when stuck at bitrate floor, then recovers
    {
        AbrConfig cfg;
        cfg.policy = AbrPolicy::SmoothnessFirst;
        cfg.target_bitrate_mbps = 10.0;
        cfg.min_bitrate_mbps = 10.0;
        cfg.target_fps = 60;
        cfg.downgrade_cooldown_ms = 1000;
        cfg.upgrade_cooldown_ms = 2000;
        AdaptiveBitrateController abr(cfg);

        const auto a1 = abr.evaluate({1000, 5.0, 90.0, 3.0, 6});
        LIGHTCAM_CHECK(a1.changed && abr.current_fps() == 30);

        // Recovery after sustained headroom
        abr.evaluate({4000, 40.0, 10.0, 0.0, 0});
        const auto rec = abr.evaluate({6000, 40.0, 10.0, 0.0, 0});
        LIGHTCAM_CHECK(rec.changed && abr.current_fps() == 60);
    }
}

void test_08_telemetry_separation_and_calculations() {
    FrameTelemetryTracker tracker(100);
    for (int i = 0; i < 60; ++i) {
        tracker.record_captured();
        tracker.record_encoded();
        tracker.record_transmitted();
        tracker.record_decoded();
        const double interval = (i % 10 == 0) ? 20.0 : 16.0;
        tracker.record_rendered(interval, {4.0, 3.0, 2.0, 1.0});
    }
    tracker.record_decode_drop(2);      // Processing failure
    tracker.record_stale_discard(5);    // Intentional low-latency discard

    const auto snap = tracker.snapshot();
    LIGHTCAM_CHECK(snap.frames_captured == 60);
    LIGHTCAM_CHECK(snap.frames_rendered == 60);
    LIGHTCAM_CHECK(snap.processing_drops.decode_dropped == 2);
    LIGHTCAM_CHECK(snap.processing_drops.total_processing_drops() == 2);
    LIGHTCAM_CHECK(snap.stale_frames_discarded == 5);
    LIGHTCAM_CHECK(snap.average_fps > 55.0 && snap.average_fps < 63.0);
    LIGHTCAM_CHECK(snap.frame_time_jitter_ms > 0.0);
    LIGHTCAM_CHECK(std::abs(snap.latency.total_end_to_end_ms() - 10.0) < 0.01);
}

void test_09_diagnostics_json_import_and_session_state() {
    const std::string sample_json = R"({
      "tool": "LightCam.Diagnostics",
      "windows_system": {
        "probe_state": "DETECTED",
        "os_name": "Windows 10",
        "build_number": 19045,
        "cpu_brand": "Intel Core i3-9100F",
        "physical_cores": 4,
        "logical_threads": 4,
        "total_ram_mb": 8192
      },
      "gpus": [
        {
          "adapter_index": 0,
          "description": "Simulated GT 710 Fixture",
          "dedicated_vram_mb": 2048,
          "driver_version": "30.0.14.7482",
          "d3d11_feature_level": "11_0",
          "is_software_adapter": false,
          "d3d11_video_probe_state": "VERIFIED",
          "d3d11_decoders": [
            {
              "codec_name": "H.264",
              "profile_state": "VERIFIED",
              "p010_supported": false,
              "resolution_checks": [
                {"label": "1080p", "width": 1920, "height": 1080, "state": "VERIFIED", "config_count": 2},
                {"label": "1440p", "width": 2560, "height": 1440, "state": "NOT TESTED", "config_count": 0}
              ]
            }
          ],
          "monitors": [{"output": "DISPLAY1", "max_width": 1920, "max_height": 1080}]
        }
      ],
      "android_adb": {
        "devices": [
          {
            "adb_state": "device",
            "manufacturer": "Samsung",
            "model": "SimM17",
            "android_version": "15",
            "api_level": 35,
            "physical_width": 1080,
            "physical_height": 2340,
            "display_probe_state": "DETECTED",
            "encoders": [
              {"codec": "H.264", "component": "c2.sec.h264.encoder", "hardware_likely": true, "state": "DETECTED", "max_width": 3840, "max_height": 2160, "max_fps": 60}
            ]
          }
        ]
      }
    })";

    const auto imp = import_diagnostics_report_json(sample_json);
    LIGHTCAM_CHECK(imp.ok);
    LIGHTCAM_CHECK(imp.capabilities.windows_decode.cpu_cores == 4);
    LIGHTCAM_CHECK(imp.capabilities.windows_decode.decoders.size() == 1);
    LIGHTCAM_CHECK(imp.capabilities.windows_decode.decoders[0].max_width == 1920); // NOT TESTED 1440p was NOT upgraded to verified
    LIGHTCAM_CHECK(imp.capabilities.android_device.physical_display == (Resolution{1080, 2340}));

    // Session state machine validation
    SessionStateMachine sm;
    LIGHTCAM_CHECK(sm.transition_to(SessionState::Discovering).allowed);
    LIGHTCAM_CHECK(sm.transition_to(SessionState::DeviceSelected).allowed);
    LIGHTCAM_CHECK(!sm.transition_to(SessionState::Streaming).allowed); // Cannot skip Connecting/StartingEngine
    LIGHTCAM_CHECK(sm.transition_to(SessionState::Connecting).allowed);
    LIGHTCAM_CHECK(sm.transition_to(SessionState::StartingEngine).allowed);
    LIGHTCAM_CHECK(sm.transition_to(SessionState::Streaming).allowed);
    LIGHTCAM_CHECK(sm.transition_to(SessionState::Stopping).allowed);
    LIGHTCAM_CHECK(sm.transition_to(SessionState::Idle).allowed);
}

} // namespace

int main() {
    test_01_all_six_profiles_and_orientations();
    test_02_invalid_resolution_and_fps();
    test_03_upscaling_honesty_classification();
    test_04_capability_intersection_and_unsupported_codecs();
    test_05_missing_and_not_tested_capabilities();
    test_06_five_optimization_modes_and_custom_preservation();
    test_07_abr_policies_and_hysteresis();
    test_08_telemetry_separation_and_calculations();
    test_09_diagnostics_json_import_and_session_state();
    std::cout << "[PASS] All 9 Milestone 2 Core + IntelligentQualityEngine unit test suites passed (simulated fixtures).\n";
    return 0;
}
