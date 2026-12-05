#include "quality_engine.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lightcam::quality {
namespace {

bool dims_fit(uint32_t max_w, uint32_t max_h, const core::Resolution& req) {
    if (max_w == 0 || max_h == 0) {
        return false;
    }
    const uint32_t max_long = std::max(max_w, max_h);
    const uint32_t max_short = std::min(max_w, max_h);
    const uint32_t req_long = std::max(req.width, req.height);
    const uint32_t req_short = std::min(req.width, req.height);
    return max_long >= req_long && max_short >= req_short;
}

const core::CodecCapability* find_best_codec_entry(
    const std::vector<core::CodecCapability>& list,
    core::VideoCodec codec,
    const core::Resolution& res,
    uint32_t fps,
    bool require_verified,
    bool& out_is_hw) {

    const core::CodecCapability* sw_fallback = nullptr;
    for (const auto& entry : list) {
        if (entry.codec != codec) {
            continue;
        }
        const bool dim_ok = dims_fit(entry.max_width, entry.max_height, res);
        const bool fps_ok = (entry.max_fps == 0 || entry.max_fps >= fps);
        if (!dim_ok || !fps_ok) {
            continue;
        }
        if (core::is_usable_capability(entry.hardware_state, require_verified)) {
            out_is_hw = true;
            return &entry;
        }
        if (core::is_usable_capability(entry.software_fallback_state, false) && sw_fallback == nullptr) {
            sw_fallback = &entry;
        }
    }
    out_is_hw = false;
    return sw_fallback;
}

core::CapabilityState combine_confidence(core::CapabilityState a, core::CapabilityState b) {
    if (a == core::CapabilityState::Unavailable || b == core::CapabilityState::Unavailable) {
        return core::CapabilityState::Unavailable;
    }
    if (a == core::CapabilityState::NotTested || b == core::CapabilityState::NotTested) {
        return core::CapabilityState::NotTested;
    }
    if (a == core::CapabilityState::Detected || b == core::CapabilityState::Detected) {
        return core::CapabilityState::Detected;
    }
    return core::CapabilityState::Verified;
}

std::string format_mbps(double mbps) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << mbps << " Mbps";
    return oss.str();
}

} // namespace

double IntelligentQualityEngine::recommend_bitrate_mbps(
    const core::Resolution& res,
    uint32_t fps,
    core::VideoCodec codec,
    OptimizationMode mode,
    double available_bandwidth_mbps) {

    const double pixels_per_sec = static_cast<double>(res.pixel_count()) * static_cast<double>(fps);
    const double base_1080p30 = 1920.0 * 1080.0 * 30.0;
    const double scale = std::max(0.25, pixels_per_sec / base_1080p30);

    // Sub-linear scaling reflects realistic codec efficiency at higher resolutions/FPS.
    double h264_base = 10.0 * std::pow(scale, 0.72);

    if (mode == OptimizationMode::UltraQuality) {
        h264_base *= 1.65;
    } else if (mode == OptimizationMode::AutoQuality) {
        h264_base *= 1.25;
    } else if (mode == OptimizationMode::AutoPerformance) {
        h264_base *= 0.90;
    } else if (mode == OptimizationMode::LowLatency) {
        h264_base *= 0.85;
    }

    double codec_factor = 1.0;
    if (codec == core::VideoCodec::HEVC) {
        codec_factor = 0.75;
    } else if (codec == core::VideoCodec::AV1) {
        codec_factor = 0.65;
    }

    double bitrate = std::clamp(h264_base * codec_factor, 2.0, 120.0);

    // Respect measured transport bandwidth with a 15% safety headroom when known.
    if (available_bandwidth_mbps > 0.0) {
        const double safe_ceiling = std::max(2.0, available_bandwidth_mbps * 0.85);
        bitrate = std::min(bitrate, safe_ceiling);
    }
    return std::round(bitrate * 10.0) / 10.0;
}

std::vector<ProfileEvaluation> IntelligentQualityEngine::evaluate_profiles(
    const core::PipelineCapabilities& caps,
    core::Orientation orientation,
    bool require_verified_hardware) const {

    auto profiles = core::standard_quality_profiles(orientation);

    // Also include Native device profile if physical display is known and distinct.
    if (caps.android_device.physical_display.width > 0 && caps.android_device.physical_display.height > 0) {
        uint32_t native_fps = 60;
        if (!caps.android_device.supported_refresh_rates.empty()) {
            native_fps = *std::max_element(
                caps.android_device.supported_refresh_rates.begin(),
                caps.android_device.supported_refresh_rates.end()
            );
        }
        const auto native_res = caps.android_device.physical_display.oriented_as(orientation);
        profiles.push_back(core::make_native_profile(native_res, native_fps));
    }

    std::vector<ProfileEvaluation> results;
    results.reserve(profiles.size());

    for (const auto& prof : profiles) {
        ProfileEvaluation ev;
        ev.profile = prof;

        const auto val = core::validate_profile(prof);
        if (!val.valid) {
            ev.supported_end_to_end = false;
            ev.classification = core::ResolutionClassification::Unsupported;
            ev.limiting_stage = "ProfileValidation";
            ev.explanation = val.error_message;
            results.push_back(std::move(ev));
            continue;
        }

        // Stage 1: Android Capture check
        if (!core::is_usable_capability(caps.android_device.capture_state, require_verified_hardware)) {
            ev.supported_end_to_end = false;
            ev.classification = core::ResolutionClassification::Unsupported;
            ev.confidence_state = caps.android_device.capture_state;
            ev.limiting_stage = "AndroidCapture";
            ev.explanation = "Android capture capability is " + core::to_string(caps.android_device.capture_state) + ".";
            results.push_back(std::move(ev));
            continue;
        }

        // Stage 2 & 4: Codec intersection (Android Encode ∩ Windows Decode)
        // Prefer HEVC/AV1 for 1440p+ when mutually HW-supported; otherwise H.264.
        std::vector<core::VideoCodec> codec_order =
            (prof.resolution.pixel_count() > 1920ULL * 1080ULL)
                ? std::vector<core::VideoCodec>{core::VideoCodec::HEVC, core::VideoCodec::AV1, core::VideoCodec::H264}
                : std::vector<core::VideoCodec>{core::VideoCodec::H264, core::VideoCodec::HEVC, core::VideoCodec::AV1};

        bool codec_found = false;
        core::VideoCodec chosen_codec = core::VideoCodec::H264;
        core::CapabilityState codec_conf = core::CapabilityState::NotTested;

        for (auto codec : codec_order) {
            bool enc_hw = false;
            bool dec_hw = false;
            const auto* enc = find_best_codec_entry(
                caps.android_device.encoders, codec, prof.resolution, prof.fps, require_verified_hardware, enc_hw);
            const auto* dec = find_best_codec_entry(
                caps.windows_decode.decoders, codec, prof.resolution, prof.fps, require_verified_hardware, dec_hw);

            if (enc != nullptr && dec != nullptr) {
                codec_found = true;
                chosen_codec = codec;
                const auto enc_st = enc_hw ? enc->hardware_state : enc->software_fallback_state;
                const auto dec_st = dec_hw ? dec->hardware_state : dec->software_fallback_state;
                codec_conf = combine_confidence(enc_st, dec_st);
                break;
            }
        }

        if (!codec_found) {
            ev.supported_end_to_end = false;
            ev.classification = core::ResolutionClassification::Unsupported;
            ev.confidence_state = core::CapabilityState::Unavailable;
            ev.limiting_stage = "CodecIntersection (AndroidEncode / WindowsDecode)";
            ev.explanation = "No mutually supported Android encoder + Windows decoder found for " +
                             prof.resolution.to_string() + "@" + std::to_string(prof.fps) + " FPS.";
            results.push_back(std::move(ev));
            continue;
        }

        // Stage 5: Windows GPU Render check
        if (!core::is_usable_capability(caps.windows_render.d3d11_state, require_verified_hardware)) {
            ev.supported_end_to_end = false;
            ev.classification = core::ResolutionClassification::Unsupported;
            ev.confidence_state = caps.windows_render.d3d11_state;
            ev.limiting_stage = "WindowsRender";
            ev.explanation = "Windows D3D11 rendering capability is " + core::to_string(caps.windows_render.d3d11_state) + ".";
            results.push_back(std::move(ev));
            continue;
        }

        // Stage 3: Transport bandwidth check (if measured)
        const double needed_mbps = recommend_bitrate_mbps(
            prof.resolution, prof.fps, chosen_codec, OptimizationMode::AutoPerformance, 0.0);
        if (caps.transport.measured_bandwidth_mbps > 0.0 &&
            caps.transport.measured_bandwidth_mbps < needed_mbps * 0.5) {
            ev.supported_end_to_end = false;
            ev.classification = core::ResolutionClassification::Unsupported;
            ev.confidence_state = caps.transport.link_state;
            ev.limiting_stage = "TransportBandwidth";
            ev.explanation = "Measured transport bandwidth (" + format_mbps(caps.transport.measured_bandwidth_mbps) +
                             ") is below minimum viable bitrate for " + prof.name + ".";
            results.push_back(std::move(ev));
            continue;
        }

        // Stage 6: Recording output check (when enabled)
        if (caps.recording.enabled && caps.recording.state == core::CapabilityState::Unavailable) {
            ev.supported_end_to_end = false;
            ev.classification = core::ResolutionClassification::Unsupported;
            ev.confidence_state = core::CapabilityState::Unavailable;
            ev.limiting_stage = "RecordingOutput";
            ev.explanation = "Recording output stage is unavailable (check disk space or muxer support).";
            results.push_back(std::move(ev));
            continue;
        }

        const auto cls = classify_resolution(prof.resolution, caps.android_device.physical_display, true);
        ev.supported_end_to_end = (cls.classification != core::ResolutionClassification::Unsupported);
        ev.classification = cls.classification;
        ev.best_codec = chosen_codec;
        ev.confidence_state = combine_confidence(
            combine_confidence(caps.android_device.capture_state, codec_conf),
            caps.windows_render.d3d11_state
        );
        ev.recommended_bitrate_mbps = recommend_bitrate_mbps(
            prof.resolution, prof.fps, chosen_codec, OptimizationMode::AutoQuality, caps.transport.measured_bandwidth_mbps);
        ev.limiting_stage = "None";
        ev.explanation = cls.explanation + " Best mutual codec: " + core::to_string(chosen_codec) + ".";
        results.push_back(std::move(ev));
    }

    return results;
}

QualityDecision IntelligentQualityEngine::decide(
    const core::PipelineCapabilities& caps,
    const QualityRequest& request) const {

    QualityDecision dec;
    dec.mode = request.mode;

    // 1. CUSTOM MODE: Strictly preserve user settings; never mutate without permission.
    if (request.mode == OptimizationMode::Custom) {
        if (!request.manual_settings.has_value()) {
            dec.valid = false;
            dec.primary_bottleneck = "MissingManualSettings";
            dec.explanation = "CUSTOM mode requires explicit manual settings; none were provided.";
            return dec;
        }

        const auto& m = request.manual_settings.value();
        const auto val = core::validate_profile(m.profile);
        dec.selected_profile = m.profile;
        dec.selected_codec = m.codec;
        dec.recommended_bitrate_mbps = m.bitrate_mbps;
        dec.target_queue_depth = m.max_queue_depth;
        dec.allow_stale_frame_discard = m.allow_stale_frame_discard;
        dec.color_space = (m.profile.resolution.pixel_count() >= 1280ULL * 720ULL)
            ? core::ColorSpace::BT709
            : core::ColorSpace::BT601;

        if (!val.valid) {
            dec.valid = false;
            dec.resolution_classification = core::ResolutionClassification::Unsupported;
            dec.primary_bottleneck = "InvalidCustomProfile";
            dec.explanation = "Manual profile rejected by validation (settings preserved unchanged): " + val.error_message;
            return dec;
        }

        bool enc_hw = false;
        bool dec_hw = false;
        const auto* enc = find_best_codec_entry(caps.android_device.encoders, m.codec, m.profile.resolution, m.profile.fps, false, enc_hw);
        const auto* win_dec = find_best_codec_entry(caps.windows_decode.decoders, m.codec, m.profile.resolution, m.profile.fps, false, dec_hw);

        dec.using_hardware_encode = enc_hw;
        dec.using_hardware_decode = dec_hw;

        const bool hw_ok = (enc != nullptr && win_dec != nullptr);
        const auto cls = classify_resolution(
            m.profile.resolution,
            caps.android_device.physical_display,
            hw_ok,
            "Selected manual codec/resolution is not supported by detected encoder/decoder."
        );
        dec.resolution_classification = cls.classification;
        dec.valid = true; // Preserve manual settings without silently altering them
        if (!hw_ok) {
            dec.warnings.push_back("Warning: Requested manual codec (" + core::to_string(m.codec) +
                                   ") or resolution is not confirmed supported on both endpoints; manual settings were preserved unchanged.");
            dec.primary_bottleneck = "UnverifiedManualCodecOrResolution";
            dec.confidence_state = core::CapabilityState::NotTested;
        } else {
            dec.confidence_state = combine_confidence(
                enc_hw ? enc->hardware_state : enc->software_fallback_state,
                dec_hw ? win_dec->hardware_state : win_dec->software_fallback_state
            );
            dec.primary_bottleneck = "None";
        }
        if (cls.classification == core::ResolutionClassification::UpscaledNonNativeDetail) {
            dec.warnings.push_back(cls.explanation);
        }
        dec.explanation = "CUSTOM mode active: manual settings (" + m.profile.resolution.to_string() + "@" +
                          std::to_string(m.profile.fps) + " FPS, " + core::to_string(m.codec) + ", " +
                          format_mbps(m.bitrate_mbps) + ") preserved exactly as requested.";
        return dec;
    }

    // 2. AUTOMATIC MODES (AutoQuality, AutoPerformance, UltraQuality, LowLatency)
    const auto evaluations = evaluate_profiles(caps, request.orientation, request.require_verified_hardware);

    std::vector<ProfileEvaluation> candidates;
    for (const auto& ev : evaluations) {
        if (!ev.supported_end_to_end) {
            continue;
        }
        if (ev.classification == core::ResolutionClassification::UpscaledNonNativeDetail &&
            !request.allow_upscaling &&
            request.mode != OptimizationMode::UltraQuality) {
            continue;
        }
        candidates.push_back(ev);
    }

    if (candidates.empty()) {
        dec.valid = false;
        dec.resolution_classification = core::ResolutionClassification::Unsupported;
        dec.confidence_state = core::CapabilityState::NotTested;
        dec.primary_bottleneck = evaluations.empty() ? "NoCapabilities" : evaluations.front().limiting_stage;
        dec.explanation = "No mutually supported profile could be selected. Primary bottleneck: " +
                          dec.primary_bottleneck + " (" +
                          (evaluations.empty() ? "No hardware report loaded" : evaluations.front().explanation) + ").";
        return dec;
    }

    auto score_candidate = [&](const ProfileEvaluation& ev) -> double {
        const double pix = static_cast<double>(ev.profile.resolution.pixel_count()) / (1920.0 * 1080.0);
        const double fps = static_cast<double>(ev.profile.fps) / 30.0;
        const double native_bonus = (ev.classification == core::ResolutionClassification::Native) ? 1.5 : 0.0;
        const double upscale_penalty = (ev.classification == core::ResolutionClassification::UpscaledNonNativeDetail) ? -1.0 : 0.0;

        switch (request.mode) {
            case OptimizationMode::AutoQuality:
                return pix * 3.0 + fps * 1.5 + native_bonus + upscale_penalty;
            case OptimizationMode::UltraQuality:
                return pix * 4.0 + fps * 2.5 + native_bonus;
            case OptimizationMode::AutoPerformance:
                return fps * 3.5 + std::min(pix, 2.0) * 1.5 + native_bonus + upscale_penalty;
            case OptimizationMode::LowLatency:
                return fps * 4.0 + (ev.best_codec == core::VideoCodec::H264 ? 1.0 : 0.5) +
                       std::min(pix, 1.8) + native_bonus + upscale_penalty;
            case OptimizationMode::Custom:
                return 0.0;
        }
        return 0.0;
    };

    const auto best_it = std::max_element(
        candidates.begin(),
        candidates.end(),
        [&](const ProfileEvaluation& a, const ProfileEvaluation& b) {
            return score_candidate(a) < score_candidate(b);
        }
    );

    const auto& chosen = *best_it;
    dec.valid = true;
    dec.selected_profile = chosen.profile;
    dec.selected_codec = chosen.best_codec;
    dec.resolution_classification = chosen.classification;
    dec.confidence_state = chosen.confidence_state;
    dec.color_space = (chosen.profile.resolution.pixel_count() >= 1280ULL * 720ULL)
        ? core::ColorSpace::BT709
        : core::ColorSpace::BT601;

    dec.recommended_bitrate_mbps = recommend_bitrate_mbps(
        chosen.profile.resolution,
        chosen.profile.fps,
        chosen.best_codec,
        request.mode,
        caps.transport.measured_bandwidth_mbps
    );

    bool enc_hw = false;
    bool dec_hw = false;
    find_best_codec_entry(caps.android_device.encoders, chosen.best_codec, chosen.profile.resolution, chosen.profile.fps, false, enc_hw);
    find_best_codec_entry(caps.windows_decode.decoders, chosen.best_codec, chosen.profile.resolution, chosen.profile.fps, false, dec_hw);
    dec.using_hardware_encode = enc_hw;
    dec.using_hardware_decode = dec_hw;

    if (request.mode == OptimizationMode::LowLatency) {
        dec.target_queue_depth = 1;
        dec.allow_stale_frame_discard = true;
    } else if (request.mode == OptimizationMode::AutoPerformance) {
        dec.target_queue_depth = 2;
        dec.allow_stale_frame_discard = true;
    } else {
        dec.target_queue_depth = 3;
        dec.allow_stale_frame_discard = false;
    }

    if (chosen.classification == core::ResolutionClassification::UpscaledNonNativeDetail) {
        dec.warnings.push_back("Selected resolution exceeds phone physical display (" +
                               caps.android_device.physical_display.to_string() +
                               ") and is labeled Upscaled (Non-Native Detail).");
    }
    if (!dec.using_hardware_decode) {
        dec.warnings.push_back("Windows hardware decode unavailable for " + core::to_string(chosen.best_codec) +
                               "; software decode fallback selected.");
    }

    dec.primary_bottleneck = "None";
    dec.explanation = "Mode " + to_string(request.mode) + " selected " + chosen.profile.resolution.to_string() +
                      "@" + std::to_string(chosen.profile.fps) + " FPS (" + core::to_string(chosen.classification) +
                      ") using " + core::to_string(chosen.best_codec) + " at " +
                      format_mbps(dec.recommended_bitrate_mbps) + " via " +
                      core::to_string(caps.transport.kind) + " [confidence: " +
                      core::to_string(chosen.confidence_state) + "].";
    return dec;
}

} // namespace lightcam::quality
