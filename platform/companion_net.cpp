#include "platform/companion_net.h"

#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace platform::companion::net {

namespace {

#ifdef _WIN32
    using Native = SOCKET;
    const Native kNone = INVALID_SOCKET;
    Native NativeOf(Handle h) { return static_cast<Native>(h); }
    Handle HandleOf(Native s) { return static_cast<Handle>(s); }
    void CloseNative(Native s) { closesocket(s); }
    void IgnoreSigPipe(Native) {}
    constexpr int kSendFlags = 0;
    bool EnsureWinsock()
    {
        static const bool ok = [] {
            WSADATA data;
            return WSAStartup(MAKEWORD(2, 2), &data) == 0;
        }();
        return ok;
    }
#else
    using Native = int;
    const Native kNone = -1;
    Native NativeOf(Handle h) { return static_cast<Native>(h); }
    Handle HandleOf(Native s) { return static_cast<Handle>(s); }
    void CloseNative(Native s) { close(s); }
    void IgnoreSigPipe(Native s)
    {
#ifdef SO_NOSIGPIPE
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#else
        (void)s;
#endif
    }
#ifdef MSG_NOSIGNAL
    constexpr int kSendFlags = MSG_NOSIGNAL;
#else
    constexpr int kSendFlags = 0;
#endif
    bool EnsureWinsock() { return true; }
#endif

    bool WaitReadable(Native s, int timeoutMs)
    {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(s, &set);
        timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
#ifdef _WIN32
        return select(0, &set, nullptr, nullptr, &tv) > 0;
#else
        return select(s + 1, &set, nullptr, nullptr, &tv) > 0;
#endif
    }

} // namespace

Handle Listener::accept(int timeoutMs)
{
    if (socket == kInvalid)
        return kInvalid;
    const Native listener = NativeOf(socket);
    if (!WaitReadable(listener, timeoutMs))
        return kInvalid;
    const Native client = ::accept(listener, nullptr, nullptr);
    if (client == kNone)
        return kInvalid;
    IgnoreSigPipe(client);
    return HandleOf(client);
}

void Listener::Close()
{
    if (socket != kInvalid) {
        CloseNative(NativeOf(socket));
        socket = kInvalid;
    }
}

bool ListenLoopback(int port, Listener* listener, int* boundPort)
{
    if (!listener || port < 0 || port > 65535)
        return false;
    listener->socket = kInvalid;
    if (!EnsureWinsock())
        return false;
    const Native s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == kNone)
        return false;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof(one));
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<unsigned short>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        CloseNative(s);
        return false;
    }
    if (listen(s, 32) != 0) {
        CloseNative(s);
        return false;
    }
    sockaddr_in bound;
    std::memset(&bound, 0, sizeof(bound));
#ifdef _WIN32
    int boundLength = sizeof(bound);
#else
    socklen_t boundLength = sizeof(bound);
#endif
    if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &boundLength) == 0 && boundPort)
        *boundPort = ntohs(bound.sin_port);
    IgnoreSigPipe(s);
    listener->socket = HandleOf(s);
    return true;
}

bool ReadRequestHead(Handle client, std::string* head)
{
    if (!head || client == kInvalid)
        return false;
    head->clear();
    const Native s = NativeOf(client);
    char buffer[4096];
    while (head->size() < 16384) {
        if (!WaitReadable(s, 2000))
            return false;
        const int n = static_cast<int>(recv(s, buffer, sizeof(buffer), 0));
        if (n <= 0)
            return false;
        head->append(buffer, static_cast<size_t>(n));
        if (head->find("\r\n\r\n") != std::string::npos)
            return true;
    }
    return false;
}

bool SendAll(Handle client, const std::string& data)
{
    if (client == kInvalid)
        return false;
    const Native s = NativeOf(client);
    size_t sent = 0;
    while (sent < data.size()) {
#ifdef _WIN32
        const int n = send(s, data.data() + sent, static_cast<int>(data.size() - sent), kSendFlags);
#else
        const int n = static_cast<int>(send(s, data.data() + sent, data.size() - sent, kSendFlags));
#endif
        if (n <= 0)
            return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

void CloseClient(Handle client)
{
    if (client != kInvalid)
        CloseNative(NativeOf(client));
}

bool LoopbackExchange(int port, const std::string& request, std::string* response)
{
    if (!response || port < 1 || port > 65535)
        return false;
    response->clear();
    if (!EnsureWinsock())
        return false;
    const Native s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == kNone)
        return false;
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<unsigned short>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
#ifdef _WIN32
    // connect() has no timeout; loopback connects at once or is refused.
    if (connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        CloseNative(s);
        return false;
    }
#else
    if (connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        CloseNative(s);
        return false;
    }
#endif
    size_t sent = 0;
    while (sent < request.size()) {
        const int n = static_cast<int>(send(s, request.data() + sent, static_cast<int>(request.size() - sent), kSendFlags));
        if (n <= 0) {
            CloseNative(s);
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    char buffer[4096];
    for (;;) {
        if (!WaitReadable(s, 2000))
            break;
        const int n = static_cast<int>(recv(s, buffer, sizeof(buffer), 0));
        if (n <= 0)
            break;
        response->append(buffer, static_cast<size_t>(n));
    }
    CloseNative(s);
    return true;
}

} // namespace platform::companion::net
