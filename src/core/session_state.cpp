#include "session_state.hpp"

namespace lightcam::core {

namespace {

bool is_valid_transition(SessionState from, SessionState to) {
    if (to == SessionState::Error && from != SessionState::Idle) {
        return true;
    }
    switch (from) {
        case SessionState::Idle:
            return to == SessionState::Discovering || to == SessionState::DeviceSelected;
        case SessionState::Discovering:
            return to == SessionState::DeviceSelected || to == SessionState::Idle;
        case SessionState::DeviceSelected:
            return to == SessionState::Authorizing || to == SessionState::Connecting || to == SessionState::Idle;
        case SessionState::Authorizing:
            return to == SessionState::Connecting || to == SessionState::Stopping || to == SessionState::Idle;
        case SessionState::Connecting:
            return to == SessionState::StartingEngine || to == SessionState::Stopping;
        case SessionState::StartingEngine:
            return to == SessionState::Streaming || to == SessionState::Stopping;
        case SessionState::Streaming:
            return to == SessionState::Reconnecting || to == SessionState::Stopping;
        case SessionState::Reconnecting:
            return to == SessionState::Streaming || to == SessionState::Stopping;
        case SessionState::Stopping:
            return to == SessionState::Idle;
        case SessionState::Error:
            return to == SessionState::Idle;
    }
    return false;
}

} // namespace

StateTransitionResult SessionStateMachine::transition_to(SessionState next, const std::string& reason) {
    const SessionState prev = state_;
    if (!is_valid_transition(prev, next)) {
        return {
            false,
            prev,
            prev,
            "Invalid session state transition: " + to_string(prev) + " -> " + to_string(next)
        };
    }

    state_ = next;
    if (next == SessionState::Error) {
        last_error_ = reason.empty() ? "Unspecified session error" : reason;
    } else if (next == SessionState::Idle) {
        last_error_.clear();
    }
    return {true, prev, state_, reason};
}

void SessionStateMachine::reset() {
    state_ = SessionState::Idle;
    last_error_.clear();
}

} // namespace lightcam::core
