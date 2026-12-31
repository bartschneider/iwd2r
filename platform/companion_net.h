// Internal: the companion server's loopback sockets, in their own translation
// unit because platform/win32_api.h's GameSpy shim declares socket(),
// bind() and struct sockaddr_in for the whole platform layer and cannot be
// included beside the real OS socket headers. No engine or Win32 shim
// headers here; companion.cpp keeps the thread and the HTTP logic.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace platform::companion::net {

using Handle = int64_t;
constexpr Handle kInvalid = -1;

// Per-connection deadlines (P1-6): a stalled client cannot hold a worker
// past these.
constexpr int kReadTimeoutMs = 1000;
constexpr int kWriteTimeoutMs = 2000;

// A listening socket on 127.0.0.1. Accepts one client at a time.
struct Listener {
    Handle socket = kInvalid;
    Handle accept(int timeoutMs);
    void Close();
};

// Binds and listens on 127.0.0.1:port (0 asks the OS for a free port);
// *boundPort is the port actually bound.
bool ListenLoopback(int port, Listener* listener, int* boundPort);

// Binds and listens on all interfaces (0.0.0.0:port); *boundPort is the
// port actually bound. Companion Bind=lan.
bool ListenAny(int port, Listener* listener, int* boundPort);

// Reads a request head (up to the blank line, bounded); true when complete.
bool ReadRequestHead(Handle client, std::string* head);

// Reads count more bytes from the client (the request body after the
// head's blank line); false on timeout or early close.
bool ReadMore(Handle client, size_t count, std::string* out);

// The machine's LAN IPv4 address (a UDP socket connected to a TEST-NET
// address, no packet sent), or "" when none is found.
std::string LocalIpv4();

// Sends all bytes or false.
bool SendAll(Handle client, const std::string& data);

void CloseClient(Handle client);

// Tests only: connects to 127.0.0.1:port, sends request, reads the whole
// response until the server closes.
bool LoopbackExchange(int port, const std::string& request, std::string* response);

// Tests only: opens a TCP connection to 127.0.0.1:port and returns its handle
// without sending anything (a stalled client); false on failure.
bool LoopbackOpen(int port, Handle* client);

// ---- UDP (the companion gamepad transport, platform/companion_pad.cpp) -----

// A UDP socket and the source address of one datagram, kept opaque so the
// callers never include the OS socket headers beside platform/win32_api.h.
struct UdpSocket {
    Handle socket = kInvalid;
};

struct UdpPeer {
    alignas(8) uint8_t storage[128] = {};
    uint32_t length = 0;
};

// Binds a UDP socket on 127.0.0.1:port (0 asks the OS for a free port);
// *boundPort is the port actually bound.
bool UdpBindLoopback(int port, UdpSocket* socket, int* boundPort);

// Binds a UDP socket on all interfaces (0.0.0.0:port); Companion Bind=lan.
bool UdpBindAny(int port, UdpSocket* socket, int* boundPort);

// An unbound UDP socket, for tests sending as the handheld.
bool UdpOpen(UdpSocket* socket);

// Sends all bytes to 127.0.0.1:port or to a received peer address.
bool UdpSendToLoopback(UdpSocket& socket, int port, const void* data, size_t size);
bool UdpSendToPeer(UdpSocket& socket, const UdpPeer& peer, const void* data, size_t size);

// Receives one datagram. timeoutMs 0 polls without waiting; false when none
// arrived (or the socket is invalid).
bool UdpRecvFrom(UdpSocket& socket, void* buffer, size_t capacity, size_t* received, UdpPeer* from, int timeoutMs);

void UdpClose(UdpSocket& socket);

}
