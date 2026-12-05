#pragma once

#include "media/framing/packet_protocol.hpp"
#include "transport/transport_interfaces.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lightcam::transport {

struct ProcessResult {
    bool launched = false;
    int exit_code = -1;
    std::string output;
};

// Isolated platform process runner for read-only / explicit ADB commands.
// Never installs drivers or silently enables USB debugging.
class IAdbProcessRunner {
public:
    virtual ~IAdbProcessRunner() = default;
    virtual ProcessResult run(const std::string& executable, const std::vector<std::string>& args) = 0;
};

// Isolated bidirectional byte-stream socket abstraction for forwarded ADB TCP links.
class IStreamSocket {
public:
    virtual ~IStreamSocket() = default;
    virtual bool connect_loopback(uint16_t port) = 0;
    virtual void close() = 0;
    virtual bool is_open() const = 0;
    // Returns bytes written (>0), 0 on would-block, <0 on disconnect/error.
    virtual int64_t send_bytes(const uint8_t* data, size_t len) = 0;
    // Returns bytes read (>0), 0 on no data available, <0 on disconnect/error.
    virtual int64_t recv_bytes(uint8_t* dst, size_t max_len) = 0;
};

struct AdbTransportConfig {
    std::string adb_executable = "adb";
    uint16_t local_forward_port = 27183;
    std::string remote_abstract_socket = "lightcam_media";
    media::ParserConfig parser_config;
};

// Primary USB transport implementation via official ADB forwarding and LCMP v1 framing.
// Hardened in Milestone 4.1 with resumable partial-write buffering: when a socket
// returns would-block (0), pending_tx_offset_ is preserved so retries NEVER retransmit
// already-sent bytes.
class AdbTransportBridge final : public IUsbTransport {
public:
    AdbTransportBridge(
        AdbTransportConfig config,
        std::shared_ptr<IAdbProcessRunner> process_runner,
        std::shared_ptr<IStreamSocket> socket);

    TransportMode mode() const override { return TransportMode::UsbAdb; }
    TransportConnectionState state() const override { return state_; }
    TransportSecurityStatus security_status() const override;
    TransportDiagnosticsSnapshot diagnostics() const override { return diag_; }

    bool is_aoa_experimental_enabled() const override { return false; }
    std::string adb_version() const override { return adb_version_; }

    TransportStatus probe_adb();
    std::vector<DiscoveredEndpoint> discover_endpoints() override;
    TransportStatus connect(const std::string& serial) override;
    TransportStatus reconnect() override;
    void disconnect() override;

    // Resumable packet transmission:
    // If a previous partial write is still pending, flushes it first.
    // On would-block, preserves pending_tx_offset_ and returns ok=false without losing or duplicating bytes.
    TransportStatus send_packet(const media::MediaPacket& packet) override;
    TransportStatus flush_pending_writes();
    bool has_pending_writes() const noexcept { return pending_tx_offset_ < pending_tx_buffer_.size(); }
    size_t pending_tx_bytes() const noexcept { return pending_tx_buffer_.size() - pending_tx_offset_; }

    std::vector<media::MediaPacket> poll_receive_packets() override;

    static std::vector<DiscoveredEndpoint> parse_adb_devices(const std::string& raw_output);
    static bool is_valid_serial(const std::string& serial);

private:
    AdbTransportConfig config_;
    std::shared_ptr<IAdbProcessRunner> runner_;
    std::shared_ptr<IStreamSocket> socket_;
    media::PacketStreamParser parser_;

    TransportConnectionState state_ = TransportConnectionState::Disconnected;
    std::string adb_version_;
    std::string active_serial_;
    bool forward_active_ = false;
    TransportDiagnosticsSnapshot diag_;

    // Resumable partial-write state (Fix #2)
    std::vector<uint8_t> pending_tx_buffer_;
    size_t pending_tx_offset_ = 0;
};

} // namespace lightcam::transport
