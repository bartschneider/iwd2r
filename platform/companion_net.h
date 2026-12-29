// Internal: the companion server's loopback sockets, in their own translation
// unit because platform/win32_api.h's GameSpy shim declares socket(),
// bind() and struct sockaddr_in for the whole platform layer and cannot be
// included beside the real OS socket headers. No engine or Win32 shim
// headers here; companion.cpp keeps the thread and the HTTP logic.
#pragma once

#include <cstdint>
#include <string>

namespace platform::companion::net {

using Handle = int64_t;
constexpr Handle kInvalid = -1;

// A listening socket on 127.0.0.1. Accepts one client at a time.
struct Listener {
    Handle socket = kInvalid;
    Handle accept(int timeoutMs);
    void Close();
};

// Binds and listens on 127.0.0.1:port (0 asks the OS for a free port);
// *boundPort is the port actually bound.
bool ListenLoopback(int port, Listener* listener, int* boundPort);

// Reads a request head (up to the blank line, bounded); true when complete.
bool ReadRequestHead(Handle client, std::string* head);

// Sends all bytes or false.
bool SendAll(Handle client, const std::string& data);

void CloseClient(Handle client);

// Tests only: connects to 127.0.0.1:port, sends request, reads the whole
// response until the server closes.
bool LoopbackExchange(int port, const std::string& request, std::string* response);

}
