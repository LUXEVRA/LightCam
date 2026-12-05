#pragma once

#include "transport/transport_interfaces.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace lightcam::transport {

constexpr uint16_t kLightCamLanDiscoveryPort = 27184;

struct LanDiscoveryBeacon {
    std::string device_id;
    std::string display_name;
    std::string lan_ip;
    uint16_t tls_port = 27185;
    std::string sha256_fingerprint;
};

// Serializes and parses LAN-only discovery beacons ("LC_BEACON|v1|...").
// Rejects non-private/public IPs and malformed SHA-256 fingerprints.
std::string serialize_lan_beacon(const LanDiscoveryBeacon& beacon);
std::optional<LanDiscoveryBeacon> parse_lan_beacon(const std::string& raw_datagram, bool allow_public_interfaces = false);

} // namespace lightcam::transport
