#include "platform/companion_net.h"

#include <chrono>
#include <cstddef>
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
#include <sys/time.h>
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

    bool WaitReady(Native s, bool write, int timeoutMs)
    {
        if (timeoutMs < 0)
            timeoutMs = 0;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(s, &set);
        timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
#ifdef _WIN32
        (void)write;
        return select(0, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv) > 0;
#else
        return select(s + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv) > 0;
#endif
    }

    bool WaitReadable(Native s, int timeoutMs)
    {
        return WaitReady(s, false, timeoutMs);
    }

    bool WaitWritable(Native s, int timeoutMs)
    {
        return WaitReady(s, true, timeoutMs);
    }

    int RemainingMs(std::chrono::steady_clock::time_point deadline)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        return left <= 0 ? -1 : static_cast<int>(left);
    }

    void SetClientTimeouts(Native client)
    {
#ifdef _WIN32
        DWORD readTimeout = kReadTimeoutMs;
        DWORD writeTimeout = kWriteTimeoutMs;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&readTimeout), sizeof(readTimeout));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&writeTimeout), sizeof(writeTimeout));
#else
        timeval readTimeout;
        readTimeout.tv_sec = kReadTimeoutMs / 1000;
        readTimeout.tv_usec = (kReadTimeoutMs % 1000) * 1000;
        timeval writeTimeout;
        writeTimeout.tv_sec = kWriteTimeoutMs / 1000;
        writeTimeout.tv_usec = (kWriteTimeoutMs % 1000) * 1000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &readTimeout, sizeof(readTimeout));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &writeTimeout, sizeof(writeTimeout));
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
    SetClientTimeouts(client);
    return HandleOf(client);
}

void Listener::Close()
{
    if (socket != kInvalid) {
        CloseNative(NativeOf(socket));
        socket = kInvalid;
    }
}

namespace {

    bool Listen(int port, bool loopback, Listener* listener, int* boundPort)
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
        address.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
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

} // namespace

bool ListenLoopback(int port, Listener* listener, int* boundPort)
{
    return Listen(port, true, listener, boundPort);
}

bool ListenAny(int port, Listener* listener, int* boundPort)
{
    return Listen(port, false, listener, boundPort);
}

std::string LocalIpv4()
{
    if (!EnsureWinsock())
        return std::string();
    const Native s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s == kNone)
        return std::string();
    sockaddr_in target;
    std::memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_port = htons(9);
    // TEST-NET-1 (192.0.2.0/24): connect() picks the outgoing interface and
    // address without sending a packet.
    target.sin_addr.s_addr = htonl(0xC0000201u);
    if (connect(s, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) != 0) {
        CloseNative(s);
        return std::string();
    }
    sockaddr_in local;
    std::memset(&local, 0, sizeof(local));
#ifdef _WIN32
    int length = sizeof(local);
#else
    socklen_t length = sizeof(local);
#endif
    std::string result;
    if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &length) == 0) {
        char text[32] = {};
        if (inet_ntop(AF_INET, &local.sin_addr, text, sizeof(text)) && text[0] != '\0')
            result = text;
    }
    CloseNative(s);
    return result;
}

bool ReadMore(Handle client, size_t count, std::string* out)
{
    if (!out || client == kInvalid)
        return false;
    const Native s = NativeOf(client);
    char buffer[4096];
    size_t got = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kReadTimeoutMs);
    while (got < count) {
        const int wait = RemainingMs(deadline);
        if (wait < 0 || !WaitReadable(s, wait))
            return false;
        const size_t want = count - got < sizeof(buffer) ? count - got : sizeof(buffer);
        const int n = static_cast<int>(recv(s, buffer, static_cast<int>(want), 0));
        if (n < 0) {
#ifndef _WIN32
            if (errno == EINTR)
                continue;
#endif
            return false;
        }
        if (n == 0)
            return false;
        out->append(buffer, static_cast<size_t>(n));
        got += static_cast<size_t>(n);
    }
    return true;
}

bool ReadRequestHead(Handle client, std::string* head)
{
    if (!head || client == kInvalid)
        return false;
    head->clear();
    const Native s = NativeOf(client);
    char buffer[4096];
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kReadTimeoutMs);
    while (head->size() < 16384) {
        const int wait = RemainingMs(deadline);
        if (wait < 0 || !WaitReadable(s, wait))
            return false;
        const int n = static_cast<int>(recv(s, buffer, sizeof(buffer), 0));
        if (n < 0) {
#ifndef _WIN32
            if (errno == EINTR)
                continue;
#endif
            return false;
        }
        if (n == 0)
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
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kWriteTimeoutMs);
    while (sent < data.size()) {
        const int wait = RemainingMs(deadline);
        if (wait < 0 || !WaitWritable(s, wait))
            return false;
#ifdef _WIN32
        const int n = send(s, data.data() + sent, static_cast<int>(data.size() - sent), kSendFlags);
#else
        const int n = static_cast<int>(send(s, data.data() + sent, data.size() - sent, kSendFlags));
#endif
        if (n < 0) {
#ifndef _WIN32
            if (errno == EINTR)
                continue;
#endif
            return false;
        }
        if (n == 0)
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

bool LoopbackOpen(int port, Handle* client)
{
    if (!client || port < 1 || port > 65535)
        return false;
    *client = kInvalid;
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
    if (connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        CloseNative(s);
        return false;
    }
    IgnoreSigPipe(s);
    *client = HandleOf(s);
    return true;
}

namespace {

    bool BindUdp(int port, bool loopback, UdpSocket* socket, int* boundPort)
    {
        if (!socket || port < 0 || port > 65535)
            return false;
        socket->socket = kInvalid;
        if (!EnsureWinsock())
            return false;
        const Native s = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s == kNone)
            return false;
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof(one));
        sockaddr_in address;
        std::memset(&address, 0, sizeof(address));
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<unsigned short>(port));
        address.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
        if (bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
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
        socket->socket = HandleOf(s);
        return true;
    }

    bool ResolveLoopback(int port, sockaddr_in* address)
    {
        if (!address || port < 1 || port > 65535)
            return false;
        std::memset(address, 0, sizeof(*address));
        address->sin_family = AF_INET;
        address->sin_port = htons(static_cast<unsigned short>(port));
        address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return true;
    }

} // namespace

bool UdpBindLoopback(int port, UdpSocket* socket, int* boundPort)
{
    return BindUdp(port, true, socket, boundPort);
}

bool UdpBindAny(int port, UdpSocket* socket, int* boundPort)
{
    return BindUdp(port, false, socket, boundPort);
}

bool UdpOpen(UdpSocket* socket)
{
    return BindUdp(0, true, socket, nullptr);
}

bool UdpSendToLoopback(UdpSocket& socket, int port, const void* data, size_t size)
{
    if (socket.socket == kInvalid || !data || size == 0)
        return false;
    if (!EnsureWinsock())
        return false;
    sockaddr_in address;
    if (!ResolveLoopback(port, &address))
        return false;
    const Native s = NativeOf(socket.socket);
    const int n = static_cast<int>(sendto(s, static_cast<const char*>(data), static_cast<int>(size), kSendFlags,
        reinterpret_cast<const sockaddr*>(&address), sizeof(address)));
    return n == static_cast<int>(size);
}

bool UdpSendToPeer(UdpSocket& socket, const UdpPeer& peer, const void* data, size_t size)
{
    if (socket.socket == kInvalid || !data || size == 0 || peer.length == 0 || peer.length > sizeof(peer.storage))
        return false;
    if (!EnsureWinsock())
        return false;
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    if (peer.length > sizeof(address))
        return false;
    std::memcpy(&address, peer.storage, peer.length);
    const Native s = NativeOf(socket.socket);
    const int n = static_cast<int>(sendto(s, static_cast<const char*>(data), static_cast<int>(size), kSendFlags,
        reinterpret_cast<const sockaddr*>(&address), static_cast<int>(peer.length)));
    return n == static_cast<int>(size);
}

bool UdpRecvFrom(UdpSocket& socket, void* buffer, size_t capacity, size_t* received, UdpPeer* from, int timeoutMs)
{
    if (received)
        *received = 0;
    if (from)
        *from = UdpPeer();
    if (socket.socket == kInvalid || !buffer || capacity == 0)
        return false;
    if (!EnsureWinsock())
        return false;
    const Native s = NativeOf(socket.socket);
    if (!WaitReadable(s, timeoutMs < 0 ? 0 : timeoutMs))
        return false;
    UdpPeer source;
    sockaddr* address = reinterpret_cast<sockaddr*>(source.storage);
#ifdef _WIN32
    int addressLength = sizeof(source.storage);
#else
    socklen_t addressLength = sizeof(source.storage);
#endif
    const int n = static_cast<int>(recvfrom(s, static_cast<char*>(buffer), static_cast<int>(capacity), 0, address, &addressLength));
    if (n <= 0)
        return false;
    source.length = static_cast<uint32_t>(addressLength);
    if (received)
        *received = static_cast<size_t>(n);
    if (from)
        *from = source;
    return true;
}

void UdpClose(UdpSocket& socket)
{
    if (socket.socket != kInvalid) {
        CloseNative(NativeOf(socket.socket));
        socket.socket = kInvalid;
    }
}

} // namespace platform::companion::net
