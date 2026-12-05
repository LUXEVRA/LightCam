#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lightcam::core {

enum class Orientation {
    Landscape,
    Portrait
};

inline std::string to_string(Orientation o) {
    return o == Orientation::Portrait ? "Portrait" : "Landscape";
}

enum class ResolutionClassification {
    Native,
    Downscaled,
    UpscaledNonNativeDetail,
    Unsupported
};

inline std::string to_string(ResolutionClassification c) {
    switch (c) {
        case ResolutionClassification::Native:                  return "Native";
        case ResolutionClassification::Downscaled:              return "Downscaled";
        case ResolutionClassification::UpscaledNonNativeDetail: return "Upscaled (Non-Native Detail)";
        case ResolutionClassification::Unsupported:             return "Unsupported";
    }
    return "Unsupported";
}

struct Resolution {
    uint32_t width = 0;
    uint32_t height = 0;

    bool operator==(const Resolution& other) const = default;
    uint64_t pixel_count() const {
        return static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
    }
    Orientation orientation() const {
        return (height > width) ? Orientation::Portrait : Orientation::Landscape;
    }
    Resolution oriented_as(Orientation target) const {
        const uint32_t long_edge = (width >= height) ? width : height;
        const uint32_t short_edge = (width >= height) ? height : width;
        if (target == Orientation::Portrait) {
            return {short_edge, long_edge};
        }
        return {long_edge, short_edge};
    }
    std::string to_string() const {
        return std::to_string(width) + "x" + std::to_string(height);
    }
};

enum class StandardProfileId {
    P1_1080P30,
    P2_1080P60,
    P3_1440P30,
    P4_1440P60,
    P5_2160P30,
    P6_2160P60,
    NativeDevice,
    Custom
};

struct QualityProfile {
    StandardProfileId id = StandardProfileId::Custom;
    std::string name;
    std::string terminology_note; // Explicitly distinguishes QHD 2560x1440 from DCI 2K 2048x1080
    Resolution resolution;
    uint32_t fps = 0;
    bool is_native_resolution = false;
    bool is_native_fps = false;
    bool is_custom = false;
    // Resolution and FPS are NEVER restricted by subscription tier.
    bool requires_paid_subscription = false;
};

struct ValidationResult {
    bool valid = false;
    std::string error_message;
};

// Returns all 6 required standard profiles (1080p/1440p/4K @ 30/60 FPS) in the requested orientation.
std::vector<QualityProfile> standard_quality_profiles(Orientation orientation = Orientation::Landscape);

// Builds a Native device resolution & refresh-rate profile without artificial 1080p ceilings.
QualityProfile make_native_profile(Resolution physical_display, uint32_t native_fps);

// Builds a Custom resolution/FPS profile.
QualityProfile make_custom_profile(uint32_t width, uint32_t height, uint32_t fps, const std::string& label = "Custom");

// Validates dimensions, codec alignment, and FPS bounds without imposing a 1080p cap.
ValidationResult validate_profile(const QualityProfile& profile, uint32_t alignment = 2);


struct ResolutionClassificationDetail {
    ResolutionClassification classification = ResolutionClassification::Unsupported;
    std::string explanation;
};

// Low-level orientation-agnostic resolution classifier in LightCam::Core
// (never calls upscaled 4K native 4K; usable by MediaPipeline without circular deps).
ResolutionClassificationDetail classify_resolution_core(
    const Resolution& target_resolution,
    const Resolution& android_physical_display,
    bool pipeline_supports_resolution,
    const std::string& unsupported_reason = {});

} // namespace lightcam::core
