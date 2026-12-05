#pragma once

#include <string>
#include <string_view>

namespace lightcam::core {

// Strict four-state capability taxonomy shared across LightCam.Diagnostics,
// LightCam.Core, and LightCam.IntelligentQualityEngine.
// Rule: NotTested is NEVER silently upgraded to Verified.
enum class CapabilityState {
    Detected,     // Reported by OS/driver/device metadata
    Verified,     // Actively validated by config/format check or real test
    Unavailable,  // Confirmed unsupported or rejected
    NotTested     // Unknown or unprobed in current environment
};

inline std::string to_string(CapabilityState state) {
    switch (state) {
        case CapabilityState::Detected:    return "DETECTED";
        case CapabilityState::Verified:    return "VERIFIED";
        case CapabilityState::Unavailable: return "UNAVAILABLE";
        case CapabilityState::NotTested:   return "NOT TESTED";
    }
    return "NOT TESTED";
}

inline CapabilityState parse_capability_state(std::string_view token) {
    if (token == "VERIFIED") return CapabilityState::Verified;
    if (token == "DETECTED") return CapabilityState::Detected;
    if (token == "UNAVAILABLE") return CapabilityState::Unavailable;
    return CapabilityState::NotTested;
}

inline bool is_usable_capability(CapabilityState state, bool require_verified = false) {
    if (require_verified) {
        return state == CapabilityState::Verified;
    }
    return state == CapabilityState::Verified || state == CapabilityState::Detected;
}

} // namespace lightcam::core
