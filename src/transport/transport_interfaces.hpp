#pragma once

#include "core/capability_state.hpp"
#include "media/framing/packet_protocol.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lightcam::transport {

enum class TransportMode {
    UsbAdb,
    UsbAoaExperimental, // Feature-flagged, device-dependent, disabled by default
    WirelessLan
};

inline std::string to_string(TransportMode m) {
    switch (m) {
        case TransportMode::UsbAdb:             return "USB (ADB)";
        case TransportMode::UsbAoaExperimental: return "USB (AOA Experimental)";
        case TransportMode::WirelessLan:        return "Wireless LAN";
    }
    return "USB (ADB)";
}

enum class TransportConnectionState {
    Disconnected,
    Discovering,
    Authorizing,
    Connecting,
    Handshaking,
    Connected,
    Reconnecting,
    Disconnecting,
    Error
};

inline std::string to_string(TransportConnectionState s) {
    switch (s) {
        case TransportConnectionState::Disconnected:  return "Disconnected";
        case TransportConnectionState::Discovering:   return "Discovering";
        case TransportConnectionState::Authorizing:   return "Authorizing";
        case TransportConnectionState::Connecting:    return "Connecting";
        case TransportConnectionState::Handshaking:   return "Handshaking";
        case TransportConnectionState::Connected:     return "Connected";
        case TransportConnectionState::Reconnecting:  return "Reconnecting";
        case TransportConnectionState::Disconnecting: return "Disconnecting";
        case TransportConnectionState::Error:         return "Error";
    }
    return "Error";
}

enum class DeviceAuthState {
    Authorized,
    Unauthorized,
    Offline,
    Unknown
};

inline std::string to_string(DeviceAuthState s) {
    switch (s) {
        case DeviceAuthState::Authorized:   return "device";
        case DeviceAuthState::Unauthorized: return "unauthorized";
        case DeviceAuthState::Offline:      return "offline";
        case DeviceAuthState::Unknown:      return "unknown";
    }
    return "unknown";
}

struct DiscoveredEndpoint {
    std::string id; // ADB serial or LAN device ID
    std::string display_name;
    std::string address; // Empty for USB, IP:port for LAN
    TransportMode mode = TransportMode::UsbAdb;
    DeviceAuthState auth_state = DeviceAuthState::Unknown;
    bool trusted = false;
    std::string diagnostic_note;
};

// Authoritative transport security state.
// IMPORTANT: Must ONLY be populated by the authenticated transport layer (e.g. TLS),
// NEVER inferred from LCMP wire flags such as FlagEncryptedLink.
struct TransportSecurityStatus {
    bool is_encrypted = false;
    bool peer_authenticated = false;
    std::string tls_provider_name = "None";
    std::string tls_version = "None";
    std::string cipher_suite = "None";
    std::string peer_fingerprint;
};

struct TransportDiagnosticsSnapshot {
    TransportMode mode = TransportMode::UsbAdb;
    TransportConnectionState state = TransportConnectionState::Disconnected;
    uint64_t bytes_sent = 0;
    uint64_t bytes_received = 0;
    uint64_t packets_sent = 0;
    uint64_t packets_received = 0;
    uint64_t reconnect_attempts = 0;
    uint64_t parse_errors = 0;
    uint64_t sequence_discontinuities = 0;
    std::string last_error;
    TransportSecurityStatus security;
};

struct TransportStatus {
    bool ok = false;
    std::string message;
};

class ITransportDiagnostics {
public:
    virtual ~ITransportDiagnostics() = default;
    virtual TransportDiagnosticsSnapshot diagnostics() const = 0;
};

class ITransportAdapter : public ITransportDiagnostics {
public:
    ~ITransportAdapter() override = default;

    virtual TransportMode mode() const = 0;
    virtual TransportConnectionState state() const = 0;
    virtual TransportSecurityStatus security_status() const = 0;

    virtual std::vector<DiscoveredEndpoint> discover_endpoints() = 0;
    virtual TransportStatus connect(const std::string& endpoint_id) = 0;
    virtual TransportStatus reconnect() = 0;
    virtual void disconnect() = 0;

    virtual TransportStatus send_packet(const media::MediaPacket& packet) = 0;
    virtual std::vector<media::MediaPacket> poll_receive_packets() = 0;
};

class IUsbTransport : public ITransportAdapter {
public:
    ~IUsbTransport() override = default;
    virtual bool is_aoa_experimental_enabled() const = 0;
    virtual std::string adb_version() const = 0;
};

class IWirelessTransport : public ITransportAdapter {
public:
    ~IWirelessTransport() override = default;
    virtual bool is_public_interface_allowed() const = 0;
    virtual TransportStatus pair_device(const std::string& device_id,
                                        const std::string& pairing_code,
                                        const std::string& peer_fingerprint) = 0;
    virtual bool revoke_trusted_device(const std::string& device_id) = 0;
    virtual bool is_device_trusted(const std::string& device_id) const = 0;
};

class IConnectionManager {
public:
    virtual ~IConnectionManager() = default;
    virtual TransportStatus select_transport(TransportMode mode) = 0;
    virtual TransportMode active_mode() const = 0;
    virtual TransportConnectionState active_state() const = 0;
    virtual void shutdown_all() = 0;
};

} // namespace lightcam::transport
