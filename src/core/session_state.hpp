#pragma once

#include <string>
#include <vector>

namespace lightcam::core {

// Session state machine matching PRD Section 7.2.
enum class SessionState {
    Idle,
    Discovering,
    DeviceSelected,
    Authorizing,
    Connecting,
    StartingEngine,
    Streaming,
    Reconnecting,
    Stopping,
    Error
};

inline std::string to_string(SessionState s) {
    switch (s) {
        case SessionState::Idle:           return "Idle";
        case SessionState::Discovering:    return "Discovering";
        case SessionState::DeviceSelected: return "DeviceSelected";
        case SessionState::Authorizing:    return "Authorizing";
        case SessionState::Connecting:     return "Connecting";
        case SessionState::StartingEngine: return "StartingEngine";
        case SessionState::Streaming:      return "Streaming";
        case SessionState::Reconnecting:   return "Reconnecting";
        case SessionState::Stopping:       return "Stopping";
        case SessionState::Error:          return "Error";
    }
    return "Error";
}

struct StateTransitionResult {
    bool allowed = false;
    SessionState previous = SessionState::Idle;
    SessionState current = SessionState::Idle;
    std::string reason;
};

class SessionStateMachine {
public:
    SessionState current() const { return state_; }
    const std::string& last_error() const { return last_error_; }

    StateTransitionResult transition_to(SessionState next, const std::string& reason = {});
    void reset();

private:
    SessionState state_ = SessionState::Idle;
    std::string last_error_;
};

} // namespace lightcam::core
