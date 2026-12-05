#include "platform_adb_backend.hpp"

#include <sstream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace lightcam::transport {

#ifdef _WIN32

namespace {
std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

std::wstring quote_arg(const std::wstring& a) {
    if (a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring q = L"\"";
    for (wchar_t ch : a) q += (ch == L'"') ? L"\\\"" : std::wstring(1, ch);
    q += L"\"";
    return q;
}
} // namespace

ProcessResult PlatformAdbProcessRunner::run(const std::string& executable, const std::vector<std::string>& args) {
    ProcessResult res;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE rpipe = nullptr, wpipe = nullptr;
    if (!CreatePipe(&rpipe, &wpipe, &sa, 0)) return res;
    SetHandleInformation(rpipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wpipe;
    si.hStdError = wpipe;

    std::wstring cmd = quote_arg(utf8_to_wide(executable));
    for (const auto& a : args) cmd += L" " + quote_arg(utf8_to_wide(a));
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');

    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wpipe);
    if (!ok) {
        CloseHandle(rpipe);
        return res;
    }

    res.launched = true;
    char tmp[4096];
    DWORD n = 0;
    while (ReadFile(rpipe, tmp, sizeof(tmp), &n, nullptr) && n > 0) {
        if (res.output.size() < 2U * 1024U * 1024U) res.output.append(tmp, n);
    }
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    res.exit_code = static_cast<int>(code);
    CloseHandle(rpipe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return res;
}

struct PlatformLoopbackSocket::Impl {
    SOCKET sock = INVALID_SOCKET;
    bool wsa_ok = false;
    Impl() {
        WSADATA wsa = {};
        wsa_ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~Impl() {
        if (sock != INVALID_SOCKET) closesocket(sock);
        if (wsa_ok) WSACleanup();
    }
};

PlatformLoopbackSocket::PlatformLoopbackSocket() : impl_(std::make_unique<Impl>()) {}
PlatformLoopbackSocket::~PlatformLoopbackSocket() { close(); }

bool PlatformLoopbackSocket::connect_loopback(uint16_t port) {
    close();
    if (!impl_->wsa_ok) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        return false;
    }
    int nodelay = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
    u_long nonblock = 1;
    ioctlsocket(s, FIONBIO, &nonblock);
    impl_->sock = s;
    return true;
}

void PlatformLoopbackSocket::close() {
    if (impl_->sock != INVALID_SOCKET) {
        closesocket(impl_->sock);
        impl_->sock = INVALID_SOCKET;
    }
}

bool PlatformLoopbackSocket::is_open() const { return impl_->sock != INVALID_SOCKET; }

int64_t PlatformLoopbackSocket::send_bytes(const uint8_t* data, size_t len) {
    if (impl_->sock == INVALID_SOCKET) return -1;
    const int n = ::send(impl_->sock, reinterpret_cast<const char*>(data), static_cast<int>(len), 0);
    if (n == SOCKET_ERROR) {
        return (WSAGetLastError() == WSAEWOULDBLOCK) ? 0 : -1;
    }
    return static_cast<int64_t>(n);
}

int64_t PlatformLoopbackSocket::recv_bytes(uint8_t* dst, size_t max_len) {
    if (impl_->sock == INVALID_SOCKET) return -1;
    const int n = ::recv(impl_->sock, reinterpret_cast<char*>(dst), static_cast<int>(max_len), 0);
    if (n == 0) return -1; // Graceful peer close
    if (n == SOCKET_ERROR) {
        return (WSAGetLastError() == WSAEWOULDBLOCK) ? 0 : -1;
    }
    return static_cast<int64_t>(n);
}

#else

ProcessResult PlatformAdbProcessRunner::run(const std::string& executable, const std::vector<std::string>& args) {
    ProcessResult res;
    std::ostringstream cmd;
    cmd << "'" << executable << "'";
    for (const auto& a : args) cmd << " '" << a << "'";
    cmd << " 2>&1";
    FILE* p = popen(cmd.str().c_str(), "r");
    if (!p) return res;
    res.launched = true;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), p) != nullptr) {
        if (res.output.size() < 2U * 1024U * 1024U) res.output += buf;
    }
    res.exit_code = pclose(p);
    return res;
}

struct PlatformLoopbackSocket::Impl {
    int fd = -1;
    ~Impl() { if (fd >= 0) ::close(fd); }
};

PlatformLoopbackSocket::PlatformLoopbackSocket() : impl_(std::make_unique<Impl>()) {}
PlatformLoopbackSocket::~PlatformLoopbackSocket() { close(); }

bool PlatformLoopbackSocket::connect_loopback(uint16_t port) {
    close();
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return false;
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(s);
        return false;
    }
    int nodelay = 1;
    ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    const int flags = ::fcntl(s, F_GETFL, 0);
    ::fcntl(s, F_SETFL, flags | O_NONBLOCK);
    impl_->fd = s;
    return true;
}

void PlatformLoopbackSocket::close() {
    if (impl_->fd >= 0) {
        ::close(impl_->fd);
        impl_->fd = -1;
    }
}

bool PlatformLoopbackSocket::is_open() const { return impl_->fd >= 0; }

int64_t PlatformLoopbackSocket::send_bytes(const uint8_t* data, size_t len) {
    if (impl_->fd < 0) return -1;
    const ssize_t n = ::send(impl_->fd, data, len, MSG_NOSIGNAL);
    if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1;
    return static_cast<int64_t>(n);
}

int64_t PlatformLoopbackSocket::recv_bytes(uint8_t* dst, size_t max_len) {
    if (impl_->fd < 0) return -1;
    const ssize_t n = ::recv(impl_->fd, dst, max_len, 0);
    if (n == 0) return -1;
    if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1;
    return static_cast<int64_t>(n);
}

#endif

} // namespace lightcam::transport
