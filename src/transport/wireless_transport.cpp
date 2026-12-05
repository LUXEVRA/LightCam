#include "wireless_transport.hpp"

#include <cctype>
#include <cstdio>

namespace lightcam::transport {

WirelessTransportManager::WirelessTransportManager(
    WirelessConfig config,
    std::shared_ptr<ITlsProvider> tls_provider)
    : config_(std::move(config)),
      tls_provider_(std::move(tls_provider)),
      parser_(config_.parser_config) {
    diag_.mode = TransportMode::WirelessLan;
    diag_.state = state_;
}

bool WirelessTransportManager::is_private_lan_or_loopback(const std::string& ip_or_host) {
    if (ip_or_host == "localhost" || ip_or_host == "::1") {
        return true;
    }
    std::string host = ip_or_host;
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        host = host.substr(0, colon);
    }

    unsigned int a = 0, b = 0, c = 0, d = 0;
    if (std::sscanf(host.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
        return false;
    }
    if (a > 255 || b > 255 || c > 255 || d > 255) {
        return false;
    }
    if (a == 127) return true;
    if (a == 10) return true;
    if (a == 192 && b == 168) return true;
    if (a == 172 && b >= 16 && b <= 31) return true;
    if (a == 169 && b == 254) return true;
    return false;
}

bool WirelessTransportManager::is_valid_sha256_fingerprint(const std::string& fp) {
    // Strict SHA-256 validation: "SHA256:" followed by either:
    // (a) exactly 64 hex chars (32 bytes), or
    // (b) exactly 32 colon-separated 2-hex-char pairs (95 chars after prefix).
    if (fp.rfind("SHA256:", 0) != 0) {
        return false;
    }
    const std::string body = fp.substr(7);
    if (body.size() == 64) {
        for (char c : body) {
            if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
        }
        return true;
    }
    if (body.size() == 95) {
        for (size_t i = 0; i < 95; ++i) {
            if ((i % 3) == 2) {
                if (body[i] != ':') return false;
            } else {
                if (!std::isxdigit(static_cast<unsigned char>(body[i]))) return false;
            }
        }
        return true;
    }
    return false;
}

bool WirelessTransportManager::register_discovered_peer(const DiscoveredEndpoint& peer) {
    if (!config_.allow_public_interfaces && !is_private_lan_or_loopback(peer.address)) {
        diag_.last_error = "Rejected non-LAN peer address (" + peer.address + "): public interfaces disabled.";
        return false;
    }
    discovered_[peer.id] = peer;
    return true;
}

std::vector<DiscoveredEndpoint> WirelessTransportManager::discover_endpoints() {
    std::vector<DiscoveredEndpoint> out;
    out.reserve(discovered_.size());
    for (const auto& [id, ep] : discovered_) {
        DiscoveredEndpoint copy = ep;
        copy.trusted = is_device_trusted(id);
        out.push_back(std::move(copy));
    }
    return out;
}

TransportStatus WirelessTransportManager::pair_device(
    const std::string&,
    const std::string&,
    const std::string&) {
    return {false, "PIN-only pairing rejected: use begin_pairing() + complete_pairing() with verified challenge and out-of-band fingerprint confirmation."};
}

TransportStatus WirelessTransportManager::begin_pairing(const std::string& device_id, std::string& out_challenge_nonce) {
    if (device_id.empty()) {
        return {false, "Device ID is required to start pairing."};
    }
    ++challenge_counter_;
    out_challenge_nonce = "LC-CHALLENGE-" + device_id + "-" + std::to_string(challenge_counter_);
    pending_challenges_[device_id] = PendingPairingChallenge{device_id, out_challenge_nonce, true};
    return {true, "Pairing challenge issued; awaiting peer response and out-of-band fingerprint confirmation."};
}

TransportStatus WirelessTransportManager::complete_pairing(
    const std::string& device_id,
    const std::string& challenge_nonce,
    const std::string& peer_challenge_response,
    const std::string& peer_fingerprint,
    bool user_confirmed_oob_fingerprint) {

    auto it = pending_challenges_.find(device_id);
    if (it == pending_challenges_.end() || !it->second.active || it->second.challenge_nonce != challenge_nonce) {
        return {false, "Pairing failed: no matching active challenge for device " + device_id + "."};
    }
    if (!user_confirmed_oob_fingerprint) {
        return {false, "Pairing rejected: user has not confirmed the out-of-band peer certificate fingerprint."};
    }
    if (!is_valid_sha256_fingerprint(peer_fingerprint)) {
        return {false, "Pairing rejected: peer fingerprint must be a valid SHA256:<hex> digest."};
    }
    // Expected challenge binding format: "<challenge_nonce>:<peer_fingerprint>"
    const std::string expected_response = challenge_nonce + ":" + peer_fingerprint;
    if (peer_challenge_response != expected_response) {
        pending_challenges_.erase(it);
        return {false, "Pairing rejected: peer challenge response did not verify against challenge and fingerprint."};
    }

    pending_challenges_.erase(it);
    trusted_[device_id] = TrustedDeviceRecord{device_id, peer_fingerprint, true, 0};
    return {true, "Device " + device_id + " paired with verified challenge and OOB-confirmed SHA256 fingerprint."};
}

bool WirelessTransportManager::revoke_trusted_device(const std::string& device_id) {
    const bool erased = trusted_.erase(device_id) > 0;
    if (erased && active_device_id_ == device_id) {
        disconnect();
    }
    return erased;
}

bool WirelessTransportManager::is_device_trusted(const std::string& device_id) const {
    auto it = trusted_.find(device_id);
    return it != trusted_.end() && it->second.oob_fingerprint_confirmed;
}

TransportStatus WirelessTransportManager::connect(const std::string& device_id) {
    if (!tls_provider_) {
        state_ = TransportConnectionState::Error;
        tls_state_ = TlsHandshakeState::AuthFailed;
        diag_.state = state_;
        diag_.last_error = "NOT_IMPLEMENTED: No ITlsProvider configured.";
        return {false, diag_.last_error};
    }

    auto peer_it = discovered_.find(device_id);
    if (peer_it == discovered_.end()) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Wireless peer not discovered: " + device_id;
        return {false, diag_.last_error};
    }

    if (!config_.allow_public_interfaces && !is_private_lan_or_loopback(peer_it->second.address)) {
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Refused connection to public interface without explicit configuration.";
        return {false, diag_.last_error};
    }

    auto trust_it = trusted_.find(device_id);
    if (trust_it == trusted_.end() || !trust_it->second.oob_fingerprint_confirmed) {
        state_ = TransportConnectionState::Authorizing;
        tls_state_ = TlsHandshakeState::AuthFailed;
        diag_.state = state_;
        diag_.last_error = "Device " + device_id + " is not paired/OOB-verified; explicit pairing required.";
        return {false, diag_.last_error};
    }

    state_ = TransportConnectionState::Handshaking;
    tls_state_ = TlsHandshakeState::ClientHelloSent;
    diag_.state = state_;

    const auto outcome = tls_provider_->perform_handshake(
        peer_it->second.address,
        trust_it->second.pinned_fingerprint
    );

    tls_state_ = outcome.state;
    security_ = outcome.security;
    diag_.security = security_;
    active_channel_ = outcome.channel;

    if (!outcome.ok ||
        outcome.state != TlsHandshakeState::Established ||
        !security_.is_encrypted ||
        !security_.peer_authenticated ||
        !active_channel_ ||
        !active_channel_->is_encrypted()) {
        active_channel_.reset();
        state_ = TransportConnectionState::Error;
        tls_state_ = TlsHandshakeState::AuthFailed;
        diag_.state = state_;
        diag_.last_error = outcome.detail.empty()
            ? "TLS handshake failed or provider returned no authenticated encrypted channel."
            : outcome.detail;
        return {false, diag_.last_error};
    }

    parser_.reset();
    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    active_device_id_ = device_id;
    state_ = TransportConnectionState::Connected;
    diag_.state = state_;
    diag_.last_error.clear();
    return {true, "Authenticated TLS wireless session established with " + device_id};
}

TransportStatus WirelessTransportManager::reconnect() {
    if (active_device_id_.empty()) {
        return {false, "No previous wireless device to reconnect."};
    }
    state_ = TransportConnectionState::Reconnecting;
    diag_.state = state_;
    ++diag_.reconnect_attempts;
    active_channel_.reset();
    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    if (tls_provider_) {
        tls_provider_->close_session();
    }
    return connect(active_device_id_);
}

void WirelessTransportManager::disconnect() {
    state_ = TransportConnectionState::Disconnecting;
    active_channel_.reset();
    if (tls_provider_) {
        tls_provider_->close_session();
    }
    parser_.reset();
    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    tls_state_ = TlsHandshakeState::Closed;
    security_ = TransportSecurityStatus{};
    state_ = TransportConnectionState::Disconnected;
    diag_.state = state_;
    diag_.security = security_;
}

bool WirelessTransportManager::check_timeout(uint64_t elapsed_ms) {
    if (elapsed_ms > config_.connect_timeout_ms &&
        (state_ == TransportConnectionState::Connecting || state_ == TransportConnectionState::Handshaking)) {
        disconnect();
        state_ = TransportConnectionState::Error;
        diag_.state = state_;
        diag_.last_error = "Wireless connection timed out after " + std::to_string(elapsed_ms) + " ms.";
        return true;
    }
    return false;
}

TransportStatus WirelessTransportManager::flush_pending_writes() {
    if (state_ != TransportConnectionState::Connected ||
        !security_.is_encrypted ||
        !security_.peer_authenticated ||
        !active_channel_ ||
        !active_channel_->is_encrypted()) {
        return {false, "NOT_IMPLEMENTED: No live authenticated TLS transport channel available."};
    }
    if (!has_pending_writes()) {
        return {true, {}};
    }

    while (pending_tx_offset_ < pending_tx_buffer_.size()) {
        const size_t remaining = pending_tx_buffer_.size() - pending_tx_offset_;
        const int64_t n = active_channel_->write_bytes(pending_tx_buffer_.data() + pending_tx_offset_, remaining);
        if (n < 0) {
            state_ = TransportConnectionState::Error;
            diag_.state = state_;
            diag_.last_error = "Encrypted TLS channel write failed (peer disconnected).";
            pending_tx_buffer_.clear();
            pending_tx_offset_ = 0;
            return {false, diag_.last_error};
        }
        if (n == 0) {
            return {false, "WOULD_BLOCK: Encrypted partial write paused at offset " + std::to_string(pending_tx_offset_) + "."};
        }
        pending_tx_offset_ += static_cast<size_t>(n);
        diag_.bytes_sent += static_cast<uint64_t>(n);
    }

    pending_tx_buffer_.clear();
    pending_tx_offset_ = 0;
    ++diag_.packets_sent;
    return {true, {}};
}

TransportStatus WirelessTransportManager::send_packet(const media::MediaPacket& packet) {
    // Hardening Fix #1: NEVER succeed or increment bytes_sent without real authenticated channel transmission.
    if (state_ != TransportConnectionState::Connected ||
        !security_.is_encrypted ||
        !security_.peer_authenticated ||
        !active_channel_ ||
        !active_channel_->is_encrypted()) {
        return {false, "NOT_IMPLEMENTED: Refused transmission without an active authenticated TLS channel."};
    }

    if (has_pending_writes()) {
        const auto flush_res = flush_pending_writes();
        if (!flush_res.ok) {
            return {false, "WOULD_BLOCK: Previous encrypted partial packet still pending."};
        }
    }

    if (!media::serialize_packet(packet, pending_tx_buffer_, config_.parser_config.max_payload_bytes)) {
        pending_tx_buffer_.clear();
        pending_tx_offset_ = 0;
        return {false, "LCMP packet serialization failed."};
    }
    pending_tx_offset_ = 0;
    return flush_pending_writes();
}

std::vector<media::MediaPacket> WirelessTransportManager::poll_receive_packets() {
    if (state_ != TransportConnectionState::Connected ||
        !active_channel_ ||
        !active_channel_->is_encrypted()) {
        return {};
    }
    uint8_t buf[8192];
    const int64_t n = active_channel_->read_bytes(buf, sizeof(buf));
    if (n < 0) {
        state_ = TransportConnectionState::Disconnected;
        diag_.state = state_;
        diag_.last_error = "Encrypted TLS channel closed by peer.";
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
