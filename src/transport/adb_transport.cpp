#include "adb_transport.hpp"

#include <cctype>
#include <sstream>

namespace lightcam::transport {
namespace {

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

} // namespace

AdbTransportBridge::AdbTransportBridge(
    AdbTransportConfig config,
    std::shared_ptr<IAdbProcessRunner> process_runner,
    std::shared_ptr<IStreamSocket> socket)
    : config_(std::move(config)),
      runner_(std::move(process_runner)),
      socket_(std::move(socket)),
      parser_(config_.parser_config) {
    diag_.mode = TransportMode::UsbAdb;
    diag_.state = state_;
}

TransportSecurityStatus AdbTransportBridge::security_status() const {
    TransportSecurityStatus sec;
    sec.is_encrypted = false;
    sec.peer_authenticated = (state_ == TransportConnectionState::Connected);
    sec.tls_provider_name = "None (USB ADB RSA Authorization)";
    return sec;
}

bool AdbTransportBridge::is_valid_serial(const std::string& serial) {
    if (serial.empty() || serial.size() > 128) return false;
    for (char c : serial) {
        const bool ok = std::isalnum(static_cast<unsigned char>(c)) ||
                        c == '.' || c == ':' || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

std::vector<DiscoveredEndpoint> AdbTransportBridge::parse_adb_devices(const std::string& raw_output) {
    std::vector<DiscoveredEndpoint> endpoints;
    std::istringstream iss(raw_output);
    std::string line;
    while (std::getline(iss, line)) {
        line = trim(line);
        if (line.empty() || line.rfind("List of devices", 0) == 0 || line[0] == '*') {
            continue;
        }
        std::istringstream ls(line);
        std::string serial;
        std::string st;
        if (!(ls >> serial >> st)) continue;

        DiscoveredEndpoint ep;
        ep.id = serial;
        ep.display_name = serial;
        ep.mode = TransportMode::UsbAdb;

        if (st == "device") {
            ep.auth_state = DeviceAuthState::Authorized;
            ep.trusted = true;
        } else if (st == "unauthorized") {
            ep.auth_state = DeviceAuthState::Unauthorized;
            ep.diagnostic_note = "USB debugging RSA prompt not yet approved on Android device.";
        } else if (st == "offline") {
            ep.auth_state = DeviceAuthState::Offline;
            ep.diagnostic_note = "Device reported offline by ADB; check cable or USB mode.";
        } else {
            ep.auth_state = DeviceAuthState::Unknown;
            ep.diagnostic_note = "Unrecognized ADB state: " + st;
        }

        std::string tok;
        while (ls >> tok) {
            if (tok.rfind("model:", 0) == 0) {
                ep.display_name = tok.substr(6);
            }
        }
        endpoints.push_back(std::move(ep));
    }
    return endpoints;
}

TransportStatus AdbTransportBridge::probe_adb() {
    if (!runner_) {
        diag_.last_error = "No IAdbProcessRunner configured.";
        return {false, diag_.last_error};
    }
    const auto res = runner_->run(config_.adb_executable, {"version"});
    if (!res.launched || res.exit_code != 0) {
        adb_version_.clear();
        diag_.last_error = "ADB executable not found or failed to execute (" + config_.adb_executable + ").";
        return {false, diag_.last_error};
    }
    std::istringstream iss(res.output);
    std::getline(iss, adb_version_);
    adb_version_ = trim(adb_version_);
    return {true, adb_version_};
}

std::vector<DiscoveredEndpoint> AdbTransportBridge::discover_endpoints() {
    state_ = TransportConnectionState::Discovering;
    diag_.state = state_;
    if (!runner_) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "ADB runner unavailable.";
        return {};
    }
    const auto res = runner_->run(config_.adb_executable, {"devices", "-l"});
    if (!res.launched || res.exit_code != 0) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Failed to run 'adb devices -l'.";
        return {};
    }
    state_ = TransportConnectionState::Disconnected;
    diag_.state = state_;
    return parse_adb_devices(res.output);
}

TransportStatus AdbTransportBridge::connect(const std::string& serial) {
    if (!is_valid_serial(serial)) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Invalid or unsafe ADB device serial rejected.";
        return {false, diag_.last_error};
    }
    if (!runner_ || !socket_) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "ADB runner or stream socket not initialized.";
        return {false, diag_.last_error};
    }

    const auto devices = discover_endpoints();
    bool found = false;
    for (const auto& d : devices) {
        if (d.id != serial) continue;
        found = true;
        if (d.auth_state == DeviceAuthState::Unauthorized) {
            state_ = TransportConnectionState::Authorizing;
            diag_.state = state_;
            diag_.last_error = "Device " + serial + " is unauthorized; user must approve RSA dialog on phone.";
            return {false, diag_.last_error};
        }
        if (d.auth_state != DeviceAuthState::Authorized) {
            state_ = TransportConnectionState::Error;
            diag_.state = state_;
            diag_.last_error = "Device " + serial + " is not ready (state: " + to_string(d.auth_state) + ").";
            return {false, diag_.last_error};
        }
    }
    if (!found) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Target ADB device not found: " + serial;
        return {false, diag_.last_error};
    }

    state_ = TransportConnectionState::Connecting;
    diag_.state = state_;

    const std::string tcp_spec = "tcp:" + std::to_string(config_.local_forward_port);
    const std::string remote_spec = "localabstract:" + config_.remote_abstract_socket;
    const auto fwd = runner_->run(config_.adb_executable, {"-s", serial, "forward", tcp_spec, remote_spec});
    if (!fwd.launched || fwd.exit_code != 0) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Failed to establish ADB port forward (" + tcp_spec + " -> " + remote_spec + ").";
        return {false, diag_.last_error};
    }
    forward_active_ = true;
    active_serial_ = serial;

    if (!socket_->connect_loopback(config_.local_forward_port)) {
        disconnect();
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "ADB forward succeeded, but loopback socket connection failed.";
        return {false, diag_.last_error};
    }

    parser_.reset();
    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    state_ = TransportConnectionState::Connected;
    diag_.state = state_;
    diag_.last_error.clear();
    diag_.security = security_status();
    return {true, "Connected to " + serial + " via ADB forward " + tcp_spec};
}

TransportStatus AdbTransportBridge::reconnect() {
    if (active_serial_.empty()) {
        return {false, "Cannot reconnect: no previous ADB device serial recorded."};
    }
    const std::string saved_serial = active_serial_;
    state_ = TransportConnectionState::Reconnecting;
    diag_.state = state_;
    ++diag_.reconnect_attempts;
    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    if (socket_ && socket_->is_open()) {
        socket_->close();
    }
    return connect(saved_serial);
}

void AdbTransportBridge::disconnect() {
    state_ = TransportConnectionState::Disconnecting;
    diag_.state = state_;
    if (socket_ && socket_->is_open()) {
        socket_->close();
    }
    if (forward_active_ && runner_ && !active_serial_.empty()) {
        const std::string tcp_spec = "tcp:" + std::to_string(config_.local_forward_port);
        runner_->run(config_.adb_executable, {"-s", active_serial_, "forward", "--remove", tcp_spec});
        forward_active_ = false;
    }
    parser_.reset();
    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    state_ = TransportConnectionState::Disconnected;
    diag_.state = state_;
    diag_.security = security_status();
}

TransportStatus AdbTransportBridge::flush_pending_writes() {
    if (state_ != TransportConnectionState::Connected || !socket_ || !socket_->is_open()) {
        return {false, "ADB transport is not connected."};
    }
    if (!has_pending_writes()) {
        return {true, {}};
    }

    while (pending_tx_offset_ < pending_tx_buffer_.size()) {
        const size_t remaining = pending_tx_buffer_.size() - pending_tx_offset_;
        const int64_t n = socket_->send_bytes(pending_tx_buffer_.data() + pending_tx_offset_, remaining);
        if (n < 0) {
            state_ = TransportConnectionState::Error;
            diag_.state = state_;
            diag_.last_error = "Socket write failed (peer disconnected).";
            pending_tx_buffer_.clear();
            pending_tx_offset_ = 0;
            return {false, diag_.last_error};
        }
        if (n == 0) {
            // Preserve exact pending_tx_offset_ so the next flush resumes at the exact unsent byte.
            return {false, "WOULD_BLOCK: Partial write paused at offset " + std::to_string(pending_tx_offset_) +
                           "/" + std::to_string(pending_tx_buffer_.size()) + "."};
        }
        pending_tx_offset_ += static_cast<size_t>(n);
        diag_.bytes_sent += static_cast<uint64_t>(n);
    }

    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    ++diag_.packets_sent;
    return {true, {}};
}

TransportStatus AdbTransportBridge::send_packet(const media::MediaPacket& packet) {
    if (state_ != TransportConnectionState::Connected || !socket_ || !socket_->is_open()) {
        return {false, "ADB transport is not connected."};
    }

    // Never drop or overwrite an in-flight partial packet.
    if (has_pending_writes()) {
        const auto flush_res = flush_pending_writes();
        if (!flush_res.ok) {
            return {false, "WOULD_BLOCK: Previous partial packet still pending (" + flush_res.message + ")."};
        }
    }

    if (!media::serialize_packet(packet, pending_tx_buffer_, config_.parser_config.max_payload_bytes)) {
        pending_tx_buffer_.clear();
        pending_tx_offset_ = 0;
        return {false, "Failed to serialize LCMP v1 packet (size limit exceeded)."};
    }
    pending_tx_offset_ = 0;
    return flush_pending_writes();
}

std::vector<media::MediaPacket> AdbTransportBridge::poll_receive_packets() {
    if (state_ != TransportConnectionState::Connected || !socket_ || !socket_->is_open()) {
        return {};
    }
    uint8_t buf[8192];
    const int64_t n = socket_->recv_bytes(buf, sizeof(buf));
    if (n < 0) {
        state_ = TransportConnectionState::Disconnected;
        diag_.state = state_;
        diag_.last_error = "ADB socket closed by peer.";
        return {};
    }
    if (n == 0) {
        return {};
    }

    diag_.bytes_received += static_cast<uint64_t>(n);
    auto parsed = parser_.feed(buf, static_cast<size_t>(n));
    diag_.sequence_discontinuities += parsed.sequence_discontinuities;
    if (!parsed.ok) {
        ++diag_.parse_errors;
        diag_.last_error = parsed.error_detail;
        return {};
    }
    diag_.packets_received += parsed.packets.size();
    return parsed.packets;
}

} // namespace lightcam::transport
