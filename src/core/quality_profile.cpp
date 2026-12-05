#include "quality_profile.hpp"

#include <algorithm>

namespace lightcam::core {

std::vector<QualityProfile> standard_quality_profiles(Orientation orientation) {
    auto orient = [orientation](uint32_t w, uint32_t h) {
        return Resolution{w, h}.oriented_as(orientation);
    };

    return {
        QualityProfile{
            StandardProfileId::P1_1080P30,
            "1080p30 (Full HD)",
            "Standard Full HD (1920x1080)",
            orient(1920, 1080),
            30,
            false, false, false, false
        },
        QualityProfile{
            StandardProfileId::P2_1080P60,
            "1080p60 (Full HD)",
            "Standard Full HD (1920x1080)",
            orient(1920, 1080),
            60,
            false, false, false, false
        },
        QualityProfile{
            StandardProfileId::P3_1440P30,
            "1440p30 (QHD / Consumer 2K)",
            "Consumer QHD 1440p (2560x1440); distinct from DCI 2K (2048x1080)",
            orient(2560, 1440),
            30,
            false, false, false, false
        },
        QualityProfile{
            StandardProfileId::P4_1440P60,
            "1440p60 (QHD / Consumer 2K)",
            "Consumer QHD 1440p (2560x1440); distinct from DCI 2K (2048x1080)",
            orient(2560, 1440),
            60,
            false, false, false, false
        },
        QualityProfile{
            StandardProfileId::P5_2160P30,
            "4K30 (2160p UHD)",
            "Consumer 4K UHD (3840x2160); distinct from DCI 4K (4096x2160)",
            orient(3840, 2160),
            30,
            false, false, false, false
        },
        QualityProfile{
            StandardProfileId::P6_2160P60,
            "4K60 (2160p UHD)",
            "Consumer 4K UHD (3840x2160); distinct from DCI 4K (4096x2160)",
            orient(3840, 2160),
            60,
            false, false, false, false
        }
    };
}

QualityProfile make_native_profile(Resolution physical_display, uint32_t native_fps) {
    QualityProfile p;
    p.id = StandardProfileId::NativeDevice;
    p.name = "Native (" + physical_display.to_string() + "@" + std::to_string(native_fps) + ")";
    p.terminology_note = "Native physical device resolution and refresh rate";
    p.resolution = physical_display;
    p.fps = native_fps;
    p.is_native_resolution = true;
    p.is_native_fps = true;
    p.is_custom = false;
    p.requires_paid_subscription = false;
    return p;
}

QualityProfile make_custom_profile(uint32_t width, uint32_t height, uint32_t fps, const std::string& label) {
    QualityProfile p;
    p.id = StandardProfileId::Custom;
    p.name = label + " (" + std::to_string(width) + "x" + std::to_string(height) + "@" + std::to_string(fps) + ")";
    p.terminology_note = "User-defined custom profile";
    p.resolution = {width, height};
    p.fps = fps;
    p.is_native_resolution = false;
    p.is_native_fps = false;
    p.is_custom = true;
    p.requires_paid_subscription = false;
    return p;
}

ValidationResult validate_profile(const QualityProfile& profile, uint32_t alignment) {
    constexpr uint32_t kMinDim = 160;
    constexpr uint32_t kMaxDim = 7680; // Supports up to 8K in architecture without artificial 1080p ceiling
    constexpr uint32_t kMinFps = 1;
    constexpr uint32_t kMaxFps = 240;

    if (profile.resolution.width == 0 || profile.resolution.height == 0) {
        return {false, "Resolution width and height must be non-zero."};
    }
    if (profile.resolution.width < kMinDim || profile.resolution.height < kMinDim) {
        return {false, "Resolution dimensions must be at least 160 pixels."};
    }
    if (profile.resolution.width > kMaxDim || profile.resolution.height > kMaxDim) {
        return {false, "Resolution dimensions exceed maximum supported architectural bound (7680px)."};
    }
    if (alignment > 1 && ((profile.resolution.width % alignment) != 0 || (profile.resolution.height % alignment) != 0)) {
        return {false, "Resolution dimensions must be divisible by codec alignment (" + std::to_string(alignment) + ")."};
    }
    if (profile.fps < kMinFps || profile.fps > kMaxFps) {
        return {false, "Frame rate must be between 1 and 240 FPS."};
    }
    if (profile.requires_paid_subscription) {
        return {false, "Policy violation: resolution and FPS profiles must never require a paid subscription."};
    }
    return {true, {}};
}


ResolutionClassificationDetail classify_resolution_core(
    const Resolution& target_resolution,
    const Resolution& android_physical_display,
    bool pipeline_supports_resolution,
    const std::string& unsupported_reason) {

    if (!pipeline_supports_resolution) {
        return {
            ResolutionClassification::Unsupported,
            unsupported_reason.empty()
                ? "Target resolution " + target_resolution.to_string() + " is not supported by the active pipeline."
                : unsupported_reason
        };
    }
    if (android_physical_display.width == 0 || android_physical_display.height == 0) {
        return {
            ResolutionClassification::Unsupported,
            "Android physical display resolution is unknown (NOT TESTED); cannot claim native detail."
        };
    }

    const uint32_t phys_long = std::max(android_physical_display.width, android_physical_display.height);
    const uint32_t phys_short = std::min(android_physical_display.width, android_physical_display.height);
    const uint32_t tgt_long = std::max(target_resolution.width, target_resolution.height);
    const uint32_t tgt_short = std::min(target_resolution.width, target_resolution.height);

    if (tgt_long == phys_long && tgt_short == phys_short) {
        return {
            ResolutionClassification::Native,
            "Matches phone physical display (" + android_physical_display.to_string() + ") 1:1 with zero scaling."
        };
    }
    if (tgt_long <= phys_long && tgt_short <= phys_short) {
        return {
            ResolutionClassification::Downscaled,
            "Downscaled from physical display (" + android_physical_display.to_string() +
            ") to " + target_resolution.to_string() + "."
        };
    }
    return {
        ResolutionClassification::UpscaledNonNativeDetail,
        "Upscaled (Non-Native Detail): phone physical display is " + android_physical_display.to_string() +
        "; outputting " + target_resolution.to_string() + " upscales source pixels and does not add genuine native detail."
    };
}

} // namespace lightcam::core
