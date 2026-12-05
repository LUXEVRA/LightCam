#pragma once

#include "core/capability_state.hpp"
#include "media/framing/packet_protocol.hpp"
#include "transport/transport_interfaces.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace lightcam::transport {

enum class TlsHandshakeState {
    Idle,
    ClientHelloSent,
    ServerCertReceived,
    PeerAuthenticated,
    Established,
    AuthFailed,
    Closed
};

inline std::string to_string(TlsHandshakeState s) {
    switch (s) {
        case TlsHandshakeState::Idle:               return "Idle";
        case TlsHandshakeState::ClientHelloSent:    return "ClientHelloSent";
        case TlsHandshakeState::ServerCertReceived: return "ServerCertReceived";
        case TlsHandshakeState::PeerAuthenticated:  return "PeerAuthenticated";
        case TlsHandshakeState::Established:        return "Established";
        case TlsHandshakeState::AuthFailed:         return "AuthFailed";
        case TlsHandshakeState::Closed:             return "Closed";
    }
    return "Idle";
}

struct TlsHandshakeOutcome {
    bool ok = false;
    TlsHandshakeState state = TlsHandshakeState::Idle;
    TransportSecurityStatus security;
    std::shared_ptr<media::ISecureTransportChannel> channel; // MUST be non-null for real transmission
    std::string detail;
};

// Abstract TLS provider interface wrapping established libraries (e.g. Windows SChannel or OpenSSL).
// LightCam NEVER implements custom cryptography and NEVER fakes TLS encryption.
class ITlsProvider {
public:
    virtual ~ITlsProvider() = default;
    virtual std::string provider_name() const = 0;
    virtual core::CapabilityState capability_state() const = 0;
    virtual TlsHandshakeOutcome perform_handshake(
        const std::string& peer_address,
        const std::string& expected_fingerprint) = 0;
    virtual void close_session() = 0;
};

// Honest unlinked placeholder when no platform TLS library is linked in the current build.
class UnlinkedTlsProvider final : public ITlsProvider {
public:
    std::string provider_name() const override { return "Unlinked (NOT_IMPLEMENTED: No TLS Backend Linked)"; }
    core::CapabilityState capability_state() const override { return core::CapabilityState::NotTested; }
    TlsHandshakeOutcome perform_handshake(const std::string&, const std::string&) override {
        return {false, TlsHandshakeState::AuthFailed, {}, nullptr,
                "NOT_IMPLEMENTED: No real TLS provider (SChannel/OpenSSL) is linked in this build."};
    }
    void close_session() override {}
};

struct PendingPairingChallenge {
    std::string device_id;
    std::string challenge_nonce;
    bool active = false;
};

struct TrustedDeviceRecord {
    std::string device_id;
    std::string pinned_fingerprint;
    bool oob_fingerprint_confirmed = false;
    uint64_t paired_timestamp_ms = 0;
};

struct WirelessConfig {
    bool allow_public_interfaces = false; // Default FALSE: restricts to RFC1918 LAN / loopback
    uint32_t connect_timeout_ms = 5000;
    media::ParserConfig parser_config;
};

class WirelessTransportManager final : public IWirelessTransport {
public:
    WirelessTransportManager(WirelessConfig config, std::shared_ptr<ITlsProvider> tls_provider);

    TransportMode mode() const override { return TransportMode::WirelessLan; }
    TransportConnectionState state() const override { return state_; }
    TransportSecurityStatus security_status() const override { return security_; }
    TransportDiagnosticsSnapshot diagnostics() const override { return diag_; }

    bool is_public_interface_allowed() const override { return config_.allow_public_interfaces; }

    // Actual mDNS/UDP LAN discovery is PENDING platform implementation; this registers discovered records.
    bool register_discovered_peer(const DiscoveredEndpoint& peer);
    std::vector<DiscoveredEndpoint> discover_endpoints() override;

    // Legacy single-step interface: explicitly refuses PIN-only pairing without challenge & OOB confirmation.
    TransportStatus pair_device(
        const std::string& device_id,
        const std::string& pairing_code,
        const std::string& peer_fingerprint) override;

    // Hardened two-step pairing requiring a session challenge AND verified out-of-band fingerprint confirmation.
    TransportStatus begin_pairing(const std::string& device_id, std::string& out_challenge_nonce);
    TransportStatus complete_pairing(
        const std::string& device_id,
        const std::string& challenge_nonce,
        const std::string& peer_challenge_response,
        const std::string& peer_fingerprint,
        bool user_confirmed_oob_fingerprint);

    bool revoke_trusted_device(const std::string& device_id) override;
    bool is_device_trusted(const std::string& device_id) const override;

    TransportStatus connect(const std::string& device_id) override;
    TransportStatus reconnect() override;
    void disconnect() override;

    bool check_timeout(uint64_t elapsed_ms);

    // Transmits ONLY over an established, authenticated ISecureTransportChannel (resumable partial writes).
    // Never returns ok=true or increments bytes_sent if no real channel transmits the bytes.
    TransportStatus send_packet(const media::MediaPacket& packet) override;
    TransportStatus flush_pending_writes();
    bool has_pending_writes() const noexcept { return pending_tx_offset_ < pending_tx_buffer_.size(); }
    std::vector<media::MediaPacket> poll_receive_packets() override;

    TlsHandshakeState tls_state() const noexcept { return tls_state_; }
    static bool is_private_lan_or_loopback(const std::string& ip_or_host);
    static bool is_valid_sha256_fingerprint(const std::string& fp);

private:
    WirelessConfig config_;
    std::shared_ptr<ITlsProvider> tls_provider_;
    std::shared_ptr<media::ISecureTransportChannel> active_channel_;
    media::PacketStreamParser parser_;

    TransportConnectionState state_ = TransportConnectionState::Disconnected;
    TlsHandshakeState tls_state_ = TlsHandshakeState::Idle;
    TransportSecurityStatus security_;
    TransportDiagnosticsSnapshot diag_;

    std::string active_device_id_;
    uint64_t challenge_counter_ = 0;
    std::unordered_map<std::string, PendingPairingChallenge> pending_challenges_;
    std::unordered_map<std::string, DiscoveredEndpoint> discovered_;
    std::unordered_map<std::string, TrustedDeviceRecord> trusted_;

    std::vector<uint8_t> pending_tx_buffer_;
    size_t pending_tx_offset_ = 0;
};

} // namespace lightcam::transport
