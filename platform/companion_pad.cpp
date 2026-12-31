#include "platform/companion_pad.h"

#include "platform/companion.h"
#include "platform/companion_net.h"
#include "platform/replay.h"

#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <random>

namespace platform::companion_pad {

namespace net = platform::companion::net;

namespace {

    // ---- Little-endian serialization --------------------------------------

    void Put16(std::vector<uint8_t>& out, uint16_t value)
    {
        out.push_back(static_cast<uint8_t>(value & 0xFFu));
        out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
    }

    void Put32(std::vector<uint8_t>& out, uint32_t value)
    {
        for (int shift = 0; shift < 32; shift += 8)
            out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }

    void Put64(std::vector<uint8_t>& out, uint64_t value)
    {
        for (int shift = 0; shift < 64; shift += 8)
            out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }

    uint16_t Get16(const uint8_t* data)
    {
        return static_cast<uint16_t>(static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8));
    }

    uint32_t Get32(const uint8_t* data)
    {
        return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8)
            | (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
    }

    uint64_t Get64(const uint8_t* data)
    {
        uint64_t value = 0;
        for (int i = 7; i >= 0; --i)
            value = (value << 8) | static_cast<uint64_t>(data[i]);
        return value;
    }

    void PutHeader(std::vector<uint8_t>& out, PacketType type)
    {
        out.push_back('I');
        out.push_back('W');
        out.push_back('D');
        out.push_back('P');
        out.push_back(kVersion);
        out.push_back(static_cast<uint8_t>(type));
        Put16(out, 0);
    }

    uint64_t NewSessionId()
    {
        std::random_device device;
        for (;;) {
            uint64_t value = 0;
            for (int i = 0; i < 4; ++i)
                value = (value << 16) | static_cast<uint64_t>(device() & 0xFFFFu);
            if (value != 0)
                return value;
        }
    }

    struct Runtime {
        int port = kDefaultPort;
        int boundPort = 0;
        bool enabled = false;
        net::UdpSocket socket;
        // Pairing and the newest accepted STATE.
        bool haveSession = false;
        uint64_t session = 0;
        bool haveSeq = false;
        uint16_t lastSeq = 0;
        bool haveState = false;
        State lastState;
        bool connected = false;
        std::chrono::steady_clock::time_point lastStateTime {};
        bool havePeer = false;
        net::UdpPeer peer;
        std::chrono::steady_clock::time_point lastPeerTime {};
        uint32_t acceptedStates = 0;
        HapticObserver hapticObserver = nullptr;
    };

    Runtime& R()
    {
        static Runtime runtime;
        return runtime;
    }

    void ResetState(Runtime& r)
    {
        r.haveSession = false;
        r.session = 0;
        r.haveSeq = false;
        r.lastSeq = 0;
        r.haveState = false;
        r.lastState = State();
        r.connected = false;
        r.lastStateTime = std::chrono::steady_clock::time_point();
        r.havePeer = false;
        r.peer = net::UdpPeer();
        r.lastPeerTime = std::chrono::steady_clock::time_point();
        r.acceptedStates = 0;
    }

    bool SamePeer(const net::UdpPeer& a, const net::UdpPeer& b)
    {
        return a.length == b.length && a.length > 0
            && std::memcmp(a.storage, b.storage, a.length) == 0;
    }

    void CloseSocket(Runtime& r)
    {
        net::UdpClose(r.socket);
        r.boundPort = 0;
        ResetState(r);
    }

    void HandleHello(Runtime& r, const Packet& packet, const net::UdpPeer& from,
        std::chrono::steady_clock::time_point now)
    {
        // Constant-time compare against the P3 per-run token; a wrong token
        // gets no ack and changes nothing.
        if (!platform::companion::TokenMatches(platform::companion::Token(), packet.hello.token))
            return;
        ResetState(r);
        r.haveSession = true;
        r.session = NewSessionId();
        r.havePeer = true;
        r.peer = from;
        r.lastPeerTime = now;
        std::vector<uint8_t> reply;
        HelloAck ack;
        ack.nonce = packet.hello.nonce;
        ack.session = r.session;
        if (!EncodeHelloAck(ack, &reply))
            return;
        net::UdpSendToPeer(r.socket, from, reply.data(), reply.size());
    }

    void HandleState(Runtime& r, const Packet& packet, const net::UdpPeer& from,
        std::chrono::steady_clock::time_point now)
    {
        const State& state = packet.state;
        if (!r.haveSession || state.session != r.session)
            return;
        // Peer pinning (P2-4): only the HELLO source address steers the pad
        // while it is fresh; after the idle timeout a new source may re-pin.
        if (r.havePeer && !SamePeer(from, r.peer)) {
            const auto idle = std::chrono::duration_cast<std::chrono::milliseconds>(now - r.lastPeerTime).count();
            if (idle <= kTimeoutMs)
                return;
        }
        if (r.haveSeq && !SequenceNewer(state.seq, r.lastSeq))
            return;
        r.haveSeq = true;
        r.lastSeq = state.seq;
        r.lastState = state;
        r.haveState = true;
        r.connected = true;
        r.lastStateTime = now;
        r.havePeer = true;
        r.peer = from;
        r.lastPeerTime = now;
        ++r.acceptedStates;
        // Heartbeat (P0-3 PC half): every 8th accepted STATE (~133 ms at
        // 60 Hz) a zero-motor HAPTIC with ack_seq = newest accepted seq, so
        // the Android shell sees PC liveness and restarts.
        if (r.acceptedStates % 8 == 0) {
            Haptic beat;
            beat.ackSeq = state.seq;
            beat.motorLeft = 0;
            beat.motorRight = 0;
            beat.durationMs = 0;
            beat.reserved = 0;
            SendHaptic(beat);
        }
    }

    void HandleDatagram(Runtime& r, const uint8_t* data, size_t size, const net::UdpPeer& from,
        std::chrono::steady_clock::time_point now)
    {
        Packet packet;
        if (!DecodePacket(data, size, &packet))
            return;
        switch (packet.type) {
        case PacketType::Hello:
            HandleHello(r, packet, from, now);
            break;
        case PacketType::State:
            HandleState(r, packet, from, now);
            break;
        case PacketType::Haptic:
        case PacketType::HelloAck:
        default:
            // PC -> pad types: not for the receiver on the PC.
            break;
        }
    }

} // namespace

// ---- Pure codec ------------------------------------------------------------

bool EncodeState(const State& state, std::vector<uint8_t>* out)
{
    if (!out)
        return false;
    out->clear();
    out->reserve(kStateSize);
    PutHeader(*out, PacketType::State);
    Put64(*out, state.session);
    Put16(*out, state.seq);
    Put32(*out, state.buttons);
    Put16(*out, static_cast<uint16_t>(state.lx));
    Put16(*out, static_cast<uint16_t>(state.ly));
    Put16(*out, static_cast<uint16_t>(state.rx));
    Put16(*out, static_cast<uint16_t>(state.ry));
    Put16(*out, state.lt);
    Put16(*out, state.rt);
    Put16(*out, state.pad);
    Put16(*out, state.reserved);
    return true;
}

bool EncodeHaptic(const Haptic& haptic, std::vector<uint8_t>* out)
{
    if (!out)
        return false;
    out->clear();
    out->reserve(kHapticSize);
    PutHeader(*out, PacketType::Haptic);
    Put16(*out, haptic.ackSeq);
    out->push_back(haptic.motorLeft);
    out->push_back(haptic.motorRight);
    Put16(*out, haptic.durationMs);
    Put16(*out, haptic.reserved);
    return true;
}

bool EncodeHello(const Hello& hello, std::vector<uint8_t>* out)
{
    if (!out || hello.token.size() != 32)
        return false;
    out->clear();
    out->reserve(kHelloSize);
    PutHeader(*out, PacketType::Hello);
    Put32(*out, hello.nonce);
    out->insert(out->end(), hello.token.begin(), hello.token.end());
    return true;
}

bool EncodeHelloAck(const HelloAck& helloAck, std::vector<uint8_t>* out)
{
    if (!out)
        return false;
    out->clear();
    out->reserve(kHelloAckSize);
    PutHeader(*out, PacketType::HelloAck);
    Put32(*out, helloAck.nonce);
    Put64(*out, helloAck.session);
    return true;
}

bool DecodePacket(const uint8_t* data, size_t size, Packet* out)
{
    if (!data || !out || size < kHeaderSize)
        return false;
    if (data[0] != 'I' || data[1] != 'W' || data[2] != 'D' || data[3] != 'P')
        return false;
    if (data[4] != kVersion)
        return false;
    if (data[6] != 0 || data[7] != 0)
        return false;
    const uint8_t type = data[5];
    Packet packet;
    switch (type) {
    case static_cast<uint8_t>(PacketType::State): {
        if (size != kStateSize)
            return false;
        packet.type = PacketType::State;
        const uint8_t* p = data + kHeaderSize;
        packet.state.session = Get64(p);
        packet.state.seq = Get16(p + 8);
        packet.state.buttons = Get32(p + 10);
        packet.state.lx = static_cast<int16_t>(Get16(p + 14));
        packet.state.ly = static_cast<int16_t>(Get16(p + 16));
        packet.state.rx = static_cast<int16_t>(Get16(p + 18));
        packet.state.ry = static_cast<int16_t>(Get16(p + 20));
        packet.state.lt = Get16(p + 22);
        packet.state.rt = Get16(p + 24);
        packet.state.pad = Get16(p + 26);
        packet.state.reserved = Get16(p + 28);
        break;
    }
    case static_cast<uint8_t>(PacketType::Haptic): {
        if (size != kHapticSize)
            return false;
        packet.type = PacketType::Haptic;
        const uint8_t* p = data + kHeaderSize;
        packet.haptic.ackSeq = Get16(p);
        packet.haptic.motorLeft = p[2];
        packet.haptic.motorRight = p[3];
        packet.haptic.durationMs = Get16(p + 4);
        packet.haptic.reserved = Get16(p + 6);
        break;
    }
    case static_cast<uint8_t>(PacketType::Hello): {
        if (size != kHelloSize)
            return false;
        packet.type = PacketType::Hello;
        const uint8_t* p = data + kHeaderSize;
        packet.hello.nonce = Get32(p);
        packet.hello.token.assign(reinterpret_cast<const char*>(p + 4), 32);
        break;
    }
    case static_cast<uint8_t>(PacketType::HelloAck): {
        if (size != kHelloAckSize)
            return false;
        packet.type = PacketType::HelloAck;
        const uint8_t* p = data + kHeaderSize;
        packet.helloAck.nonce = Get32(p);
        packet.helloAck.session = Get64(p + 4);
        break;
    }
    default:
        return false;
    }
    *out = packet;
    return true;
}

uint32_t PadStateButtons(const gamepad::PadState& pad)
{
    uint32_t bits = 0;
    if (pad.a)
        bits |= kButtonA;
    if (pad.b)
        bits |= kButtonB;
    if (pad.x)
        bits |= kButtonX;
    if (pad.y)
        bits |= kButtonY;
    if (pad.lb)
        bits |= kButtonLb;
    if (pad.rb)
        bits |= kButtonRb;
    if (pad.back)
        bits |= kButtonBack;
    if (pad.start)
        bits |= kButtonStart;
    if (pad.ls)
        bits |= kButtonLs;
    if (pad.rs)
        bits |= kButtonRs;
    if (pad.dpadUp)
        bits |= kButtonDpadUp;
    if (pad.dpadDown)
        bits |= kButtonDpadDown;
    if (pad.dpadLeft)
        bits |= kButtonDpadLeft;
    if (pad.dpadRight)
        bits |= kButtonDpadRight;
    if (pad.paddleLeft)
        bits |= kButtonPaddleLeft;
    if (pad.paddleRight)
        bits |= kButtonPaddleRight;
    return bits;
}

gamepad::PadState StateToPad(const State& state)
{
    auto triggerRaw = [](uint16_t value) {
        return value > 32767u ? static_cast<int16_t>(32767) : static_cast<int16_t>(value);
    };
    gamepad::PadState pad = gamepad::Normalize(
        state.lx, state.ly, state.rx, state.ry, triggerRaw(state.lt), triggerRaw(state.rt));
    pad.a = (state.buttons & kButtonA) != 0;
    pad.b = (state.buttons & kButtonB) != 0;
    pad.x = (state.buttons & kButtonX) != 0;
    pad.y = (state.buttons & kButtonY) != 0;
    pad.lb = (state.buttons & kButtonLb) != 0;
    pad.rb = (state.buttons & kButtonRb) != 0;
    pad.back = (state.buttons & kButtonBack) != 0;
    pad.start = (state.buttons & kButtonStart) != 0;
    pad.ls = (state.buttons & kButtonLs) != 0;
    pad.rs = (state.buttons & kButtonRs) != 0;
    pad.dpadUp = (state.buttons & kButtonDpadUp) != 0;
    pad.dpadDown = (state.buttons & kButtonDpadDown) != 0;
    pad.dpadLeft = (state.buttons & kButtonDpadLeft) != 0;
    pad.dpadRight = (state.buttons & kButtonDpadRight) != 0;
    pad.paddleLeft = (state.buttons & kButtonPaddleLeft) != 0;
    pad.paddleRight = (state.buttons & kButtonPaddleRight) != 0;
    return pad;
}

bool SequenceNewer(uint16_t seq, uint16_t last)
{
    return static_cast<int16_t>(static_cast<uint16_t>(seq - last)) > 0;
}

bool ParsePort(const char* text, int* port)
{
    if (port)
        *port = kDefaultPort;
    if (!text)
        return true;
    std::string value(text);
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())))
        value.erase(value.begin());
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())))
        value.pop_back();
    if (value.empty())
        return true;
    if (value.size() > 5)
        return false;
    int parsed = 0;
    for (const char c : value) {
        if (c < '0' || c > '9')
            return false;
        parsed = parsed * 10 + (c - '0');
    }
    if (parsed < 1 || parsed > 65535)
        return false;
    if (port)
        *port = parsed;
    return true;
}

// ---- Socket lifecycle and polling ------------------------------------------

void SetPort(int port)
{
    // 0 asks the OS for a free port (tests).
    if (port < 0 || port > 65535)
        return;
    Runtime& r = R();
    if (!r.enabled)
        r.port = port;
}

int Port()
{
    return R().port;
}

void SetEnabled(bool enabled)
{
    Runtime& r = R();
    if (!enabled) {
        CloseSocket(r);
        r.enabled = false;
        return;
    }
    if (r.enabled)
        return;
    if (platform::replay::Active())
        return;
    const bool lan = platform::companion::GetBind() == platform::companion::BindAddress::Lan;
    int bound = 0;
    if (!(lan ? net::UdpBindAny(r.port, &r.socket, &bound) : net::UdpBindLoopback(r.port, &r.socket, &bound))) {
        r.enabled = false;
        std::fprintf(stderr, "iwd2r: companion: could not bind udp pad on %s:%d\n", lan ? "0.0.0.0" : "127.0.0.1", r.port);
        return;
    }
    r.boundPort = bound;
    r.port = bound;
    ResetState(r);
    r.enabled = true;
    std::fprintf(stderr, "iwd2r: companion: udp pad on %s:%d\n", lan ? "0.0.0.0" : "127.0.0.1", r.boundPort);
}

bool Enabled() { return R().enabled; }

bool Listening() { return R().socket.socket != net::kInvalid; }

int BoundPort() { return R().boundPort; }

void ResetForTest()
{
    ResetState(R());
    R().hapticObserver = nullptr;
}

bool PollUdpPad(gamepad::PadState* pad, bool* connected)
{
    if (connected)
        *connected = false;
    Runtime& r = R();
    if (!r.enabled || r.socket.socket == net::kInvalid)
        return false;
    if (platform::replay::Active())
        return false;
    const auto now = std::chrono::steady_clock::now();
    uint8_t buffer[512];
    for (;;) {
        net::UdpPeer from;
        size_t received = 0;
        if (!net::UdpRecvFrom(r.socket, buffer, sizeof(buffer), &received, &from, 0))
            break;
        HandleDatagram(r, buffer, received, from, now);
    }
    if (!r.haveState)
        return false;
    if (r.connected) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - r.lastStateTime).count();
        if (elapsed > kTimeoutMs)
            r.connected = false;
    }
    if (!r.connected)
        return false;
    if (pad)
        *pad = StateToPad(r.lastState);
    if (connected)
        *connected = true;
    return true;
}

bool SendHaptic(const Haptic& haptic)
{
    Runtime& r = R();
    if (!r.enabled || !r.havePeer || r.socket.socket == net::kInvalid || platform::replay::Active())
        return false;
    std::vector<uint8_t> packet;
    if (!EncodeHaptic(haptic, &packet))
        return false;
    if (r.hapticObserver)
        r.hapticObserver(haptic);
    return net::UdpSendToPeer(r.socket, r.peer, packet.data(), packet.size());
}

bool EmitPulse(uint8_t motorLeft, uint8_t motorRight, uint16_t durationMs)
{
    Runtime& r = R();
    if (!r.enabled || !r.havePeer || !r.connected || !r.haveState || r.socket.socket == net::kInvalid
        || platform::replay::Active())
        return false;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - r.lastStateTime).count();
    if (elapsed > kTimeoutMs)
        return false;
    Haptic haptic;
    haptic.ackSeq = r.lastSeq;
    haptic.motorLeft = motorLeft;
    haptic.motorRight = motorRight;
    haptic.durationMs = durationMs;
    haptic.reserved = 0;
    return SendHaptic(haptic);
}

void SetHapticObserverForTest(HapticObserver observer)
{
    R().hapticObserver = observer;
}

} // namespace platform::companion_pad
