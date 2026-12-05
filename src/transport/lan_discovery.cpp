#include "lan_discovery.hpp"

#include "transport/wireless_transport.hpp"

#include <sstream>
#include <vector>

namespace lightcam::transport {

std::string serialize_lan_beacon(const LanDiscoveryBeacon& beacon) {
    return "LC_BEACON|v1|" + beacon.device_id + "|" + beacon.display_name + "|" +
           beacon.lan_ip + "|" + std::to_string(beacon.tls_port) + "|" + beacon.sha256_fingerprint;
}

std::optional<LanDiscoveryBeacon> parse_lan_beacon(const std::string& raw_datagram, bool allow_public_interfaces) {
    if (raw_datagram.size() > 512) return std::nullopt;
    std::vector<std::string> parts;
    std::stringstream ss(raw_datagram);
    std::string item;
    while (std::getline(ss, item, '|')) {
        parts.push_back(item);
    }
    if (parts.size() != 7 || parts[0] != "LC_BEACON" || parts[1] != "v1") {
        return std::nullopt;
    }

    LanDiscoveryBeacon b;
    b.device_id = parts[2];
    b.display_name = parts[3];
    b.lan_ip = parts[4];
    const int port = std::atoi(parts[5].c_str());
    if (port <= 0 || port > 65535) return std::nullopt;
    b.tls_port = static_cast<uint16_t>(port);
    b.sha256_fingerprint = parts[6];

    if (b.device_id.empty() || !WirelessTransportManager::is_valid_sha256_fingerprint(b.sha256_fingerprint)) {
        return std::nullopt;
    }
    if (!allow_public_interfaces && !WirelessTransportManager::is_private_lan_or_loopback(b.lan_ip)) {
        return std::nullopt;
    }
    return b;
}

} // namespace lightcam::transport
