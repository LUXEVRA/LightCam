#pragma once

#include "transport/adb_transport.hpp"

#include <memory>

namespace lightcam::transport {

// Production platform-native IAdbProcessRunner (Win32 CreateProcessW on Windows; POSIX popen on Linux).
class PlatformAdbProcessRunner final : public IAdbProcessRunner {
public:
    ProcessResult run(const std::string& executable, const std::vector<std::string>& args) override;
};

// Production non-blocking loopback TCP socket (WinSock2 on Windows; POSIX BSD sockets on Linux).
// Properly translates WSAEWOULDBLOCK / EAGAIN into return value 0 for resumable partial writes.
class PlatformLoopbackSocket final : public IStreamSocket {
public:
    PlatformLoopbackSocket();
    ~PlatformLoopbackSocket() override;

    PlatformLoopbackSocket(const PlatformLoopbackSocket&) = delete;
    PlatformLoopbackSocket& operator=(const PlatformLoopbackSocket&) = delete;

    bool connect_loopback(uint16_t port) override;
    void close() override;
    bool is_open() const override;
    int64_t send_bytes(const uint8_t* data, size_t len) override;
    int64_t recv_bytes(uint8_t* dst, size_t max_len) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lightcam::transport
