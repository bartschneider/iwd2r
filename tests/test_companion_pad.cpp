#define NOMINMAX
#include <catch2/catch_test_macros.hpp>

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CGameSprite.h"
#include "CScreenOptions.h"
#include "CScreenWorld.h"
#include "engine_world.h"
#include "platform/companion.h"
#include "platform/companion_net.h"
#include "platform/companion_pad.h"
#include "platform/gamepad.h"
#include "platform/replay.h"
#include "platform/win32_api.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace platform::companion_pad;
using platform::gamepad::Key;
using platform::gamepad::Mapper;
using platform::gamepad::Mode;
using platform::gamepad::Output;
using platform::gamepad::PadState;
using platform::gamepad::World;

namespace {

namespace net = platform::companion::net;

struct PadGuard {
    bool gamepadBefore = platform::gamepad::Enabled();
    ~PadGuard()
    {
        platform::companion_pad::SetHapticObserverForTest(nullptr);
        platform::companion_pad::SetEnabled(false);
        platform::companion_pad::ResetForTest();
        platform::companion_pad::SetPort(kDefaultPort);
        platform::gamepad::SetEnabled(gamepadBefore);
        platform::replay::SetActiveForTest(-1);
        platform::companion::SetEnabled(false);
    }
};

std::vector<Haptic> g_observedHaptics;

void ObserveHaptic(const Haptic& haptic)
{
    g_observedHaptics.push_back(haptic);
}

struct Client {
    net::UdpSocket socket;
    Client() { net::UdpOpen(&socket); }
    ~Client() { net::UdpClose(socket); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    bool Send(int port, const std::vector<uint8_t>& bytes)
    {
        return net::UdpSendToLoopback(socket, port, bytes.data(), bytes.size());
    }

    bool Recv(std::vector<uint8_t>* out, int timeoutMs)
    {
        uint8_t buffer[512];
        size_t received = 0;
        net::UdpPeer from;
        if (!net::UdpRecvFrom(socket, buffer, sizeof(buffer), &received, &from, timeoutMs))
            return false;
        out->assign(buffer, buffer + received);
        return true;
    }
};

bool StartPad(std::string* token, int* port)
{
    platform::companion::SetPort(0);
    platform::companion::SetEnabled(true);
    if (!platform::companion::Listening())
        return false;
    *token = platform::companion::Token();
    platform::companion_pad::SetPort(0);
    platform::companion_pad::SetEnabled(true);
    if (!platform::companion_pad::Listening())
        return false;
    *port = platform::companion_pad::BoundPort();
    return *port > 0;
}

bool SendHello(Client& client, int port, const std::string& token, uint32_t nonce)
{
    Hello hello;
    hello.nonce = nonce;
    hello.token = token;
    std::vector<uint8_t> packet;
    return EncodeHello(hello, &packet) && client.Send(port, packet);
}

bool SamePad(const PadState& a, const PadState& b)
{
    return a.lx == b.lx && a.ly == b.ly && a.rx == b.rx && a.ry == b.ry
        && a.lt == b.lt && a.rt == b.rt && a.a == b.a && a.b == b.b && a.x == b.x && a.y == b.y
        && a.lb == b.lb && a.rb == b.rb && a.back == b.back && a.start == b.start
        && a.ls == b.ls && a.rs == b.rs && a.paddleLeft == b.paddleLeft && a.paddleRight == b.paddleRight
        && a.dpadUp == b.dpadUp && a.dpadDown == b.dpadDown
        && a.dpadLeft == b.dpadLeft && a.dpadRight == b.dpadRight;
}

void LetDatagramLand()
{
    // Loopback UDP delivery is asynchronous: give the kernel a moment before
    // polling a packet that is expected to be dropped.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

bool WaitForPad(const State& expected)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
    for (;;) {
        PadState pad;
        bool connected = false;
        const bool ok = PollUdpPad(&pad, &connected);
        if (ok && connected && SamePad(pad, StateToPad(expected)))
            return true;
        if (std::chrono::steady_clock::now() >= deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

bool Pair(Client& client, int port, const std::string& token, uint64_t* session)
{
    if (!SendHello(client, port, token, 0x11223344))
        return false;
    for (int attempt = 0; attempt < 200; ++attempt) {
        PadState pad;
        bool connected = false;
        PollUdpPad(&pad, &connected);
        std::vector<uint8_t> reply;
        if (!client.Recv(&reply, 5))
            continue;
        Packet decoded;
        if (!DecodePacket(reply.data(), reply.size(), &decoded) || decoded.type != PacketType::HelloAck)
            return false;
        if (decoded.helloAck.nonce != 0x11223344u)
            return false;
        *session = decoded.helloAck.session;
        return *session != 0;
    }
    return false;
}

bool SendState(Client& client, int port, const State& state)
{
    std::vector<uint8_t> packet;
    return EncodeState(state, &packet) && client.Send(port, packet);
}

PadState LocalPad(const State& state)
{
    auto trigger = [](uint16_t value) {
        return value > 32767u ? static_cast<int16_t>(32767) : static_cast<int16_t>(value);
    };
    PadState pad = platform::gamepad::Normalize(
        state.lx, state.ly, state.rx, state.ry, trigger(state.lt), trigger(state.rt));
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

void CheckSameOutput(const Output& a, const Output& b)
{
    CHECK(a.active == b.active);
    CHECK(a.mode == b.mode);
    CHECK(a.cursorX == b.cursorX);
    CHECK(a.cursorY == b.cursorY);
    CHECK(a.cursorOwned == b.cursorOwned);
    CHECK(a.target == b.target);
    CHECK(a.wheel == b.wheel);
    CHECK(a.focus == b.focus);
    CHECK(a.dialogOption == b.dialogOption);
    CHECK(a.dialogScroll == b.dialogScroll);
    CHECK(a.radial == b.radial);
    CHECK(a.wheelSelection == b.wheelSelection);
    REQUIRE(a.keys.size() == b.keys.size());
    for (size_t i = 0; i < a.keys.size(); ++i) {
        CHECK(a.keys[i].vk == b.keys[i].vk);
        CHECK(a.keys[i].down == b.keys[i].down);
        CHECK(a.keys[i].repeat == b.keys[i].repeat);
    }
}

World BaseWorld()
{
    World world;
    world.width = 800;
    world.height = 600;
    world.view = { 0, 0, 800, 520 };
    world.partySize = 1;
    world.leaderIndex = 0;
    world.hasLeader = true;
    world.leaderX = 300;
    world.leaderY = 300;
    world.hasLeaderScreen = true;
    world.leaderScreenX = 400;
    world.leaderScreenY = 300;
    world.facing = 12;
    return world;
}

}

TEST_CASE("companion pad: codecs round-trip all four packet types and reject bad frames", "[companion][pad]")
{
    // STATE, with every field at an awkward value.
    State state;
    state.session = 0x0102030405060708ull;
    state.seq = 0xBEEF;
    state.buttons = 0x3FFFu;
    state.lx = -32768;
    state.ly = 32767;
    state.rx = -1234;
    state.ry = 5678;
    state.lt = 0;
    state.rt = 32767;
    state.pad = 7;
    state.reserved = 0;
    std::vector<uint8_t> bytes;
    REQUIRE(EncodeState(state, &bytes));
    REQUIRE(bytes.size() == kStateSize);
    CHECK(bytes[0] == 'I');
    CHECK(bytes[1] == 'W');
    CHECK(bytes[2] == 'D');
    CHECK(bytes[3] == 'P');
    CHECK(bytes[4] == 1);
    CHECK(bytes[5] == 1);
    CHECK(bytes[6] == 0);
    CHECK(bytes[7] == 0);
    Packet packet;
    REQUIRE(DecodePacket(bytes.data(), bytes.size(), &packet));
    CHECK(packet.type == PacketType::State);
    CHECK(packet.state.session == state.session);
    CHECK(packet.state.seq == state.seq);
    CHECK(packet.state.buttons == state.buttons);
    CHECK(packet.state.lx == state.lx);
    CHECK(packet.state.ly == state.ly);
    CHECK(packet.state.rx == state.rx);
    CHECK(packet.state.ry == state.ry);
    CHECK(packet.state.lt == state.lt);
    CHECK(packet.state.rt == state.rt);
    CHECK(packet.state.pad == state.pad);
    CHECK(packet.state.reserved == state.reserved);

    // HAPTIC.
    Haptic haptic;
    haptic.ackSeq = 0x1234;
    haptic.motorLeft = 200;
    haptic.motorRight = 17;
    haptic.durationMs = 1500;
    REQUIRE(EncodeHaptic(haptic, &bytes));
    REQUIRE(bytes.size() == kHapticSize);
    CHECK(bytes[5] == 2);
    REQUIRE(DecodePacket(bytes.data(), bytes.size(), &packet));
    CHECK(packet.type == PacketType::Haptic);
    CHECK(packet.haptic.ackSeq == haptic.ackSeq);
    CHECK(packet.haptic.motorLeft == haptic.motorLeft);
    CHECK(packet.haptic.motorRight == haptic.motorRight);
    CHECK(packet.haptic.durationMs == haptic.durationMs);

    // HELLO.
    Hello hello;
    hello.nonce = 0xA1B2C3D4u;
    hello.token = "0123456789abcdef0123456789abcdef";
    REQUIRE(EncodeHello(hello, &bytes));
    REQUIRE(bytes.size() == kHelloSize);
    CHECK(bytes[5] == 3);
    REQUIRE(DecodePacket(bytes.data(), bytes.size(), &packet));
    CHECK(packet.type == PacketType::Hello);
    CHECK(packet.hello.nonce == hello.nonce);
    CHECK(packet.hello.token == hello.token);

    // HELLO_ACK.
    HelloAck ack;
    ack.nonce = hello.nonce;
    ack.session = 0xDEADBEEFCAFEBABEull;
    REQUIRE(EncodeHelloAck(ack, &bytes));
    REQUIRE(bytes.size() == kHelloAckSize);
    CHECK(bytes[5] == 4);
    REQUIRE(DecodePacket(bytes.data(), bytes.size(), &packet));
    CHECK(packet.type == PacketType::HelloAck);
    CHECK(packet.helloAck.nonce == ack.nonce);
    CHECK(packet.helloAck.session == ack.session);

    // A HELLO token must be exactly 32 bytes.
    Hello shortHello = hello;
    shortHello.token = "short";
    std::vector<uint8_t> bad;
    CHECK_FALSE(EncodeHello(shortHello, &bad));

    // Bad magic, version, type, reserved and length are all dropped.
    std::vector<uint8_t> good;
    REQUIRE(EncodeState(state, &good));
    std::vector<uint8_t> mutated = good;
    mutated[0] = 'X';
    CHECK_FALSE(DecodePacket(mutated.data(), mutated.size(), &packet));
    mutated = good;
    mutated[4] = 2;
    CHECK_FALSE(DecodePacket(mutated.data(), mutated.size(), &packet));
    mutated = good;
    mutated[5] = 0;
    CHECK_FALSE(DecodePacket(mutated.data(), mutated.size(), &packet));
    mutated = good;
    mutated[5] = 5;
    CHECK_FALSE(DecodePacket(mutated.data(), mutated.size(), &packet));
    mutated = good;
    mutated[6] = 1;
    CHECK_FALSE(DecodePacket(mutated.data(), mutated.size(), &packet));
    mutated = good;
    mutated.push_back(0);
    CHECK_FALSE(DecodePacket(mutated.data(), mutated.size(), &packet));
    CHECK_FALSE(DecodePacket(good.data(), good.size() - 1, &packet));
    CHECK_FALSE(DecodePacket(good.data(), 4, &packet));
    CHECK_FALSE(DecodePacket(nullptr, 0, &packet));

    // Every other type rejects both a short and a long frame too.
    const PacketType types[4] = { PacketType::State, PacketType::Haptic, PacketType::Hello, PacketType::HelloAck };
    for (const PacketType type : types) {
        std::vector<uint8_t> frame;
        if (type == PacketType::State)
            EncodeState(state, &frame);
        else if (type == PacketType::Haptic)
            EncodeHaptic(haptic, &frame);
        else if (type == PacketType::Hello)
            EncodeHello(hello, &frame);
        else
            EncodeHelloAck(ack, &frame);
        frame.pop_back();
        CHECK_FALSE(DecodePacket(frame.data(), frame.size(), &packet));
        frame.push_back(0);
        frame.push_back(0);
        CHECK_FALSE(DecodePacket(frame.data(), frame.size(), &packet));
    }
}

TEST_CASE("companion pad: all 16 button bits and the normalized axes map to PadState", "[companion][pad]")
{
    State state;
    for (int bit = 0; bit < 16; ++bit) {
        state.buttons = 1u << bit;
        const PadState pad = StateToPad(state);
        CHECK(PadStateButtons(pad) == (1u << bit));
        const bool flags[16] = {
            pad.a, pad.b, pad.x, pad.y, pad.lb, pad.rb, pad.back, pad.start,
            pad.ls, pad.rs, pad.dpadUp, pad.dpadDown, pad.dpadLeft, pad.dpadRight,
            pad.paddleLeft, pad.paddleRight
        };
        for (int other = 0; other < 16; ++other)
            CHECK(flags[other] == (other == bit));
    }
    // Bits 16..31 are reserved and ignored.
    state.buttons = 0xFFFF0000u;
    CHECK(PadStateButtons(StateToPad(state)) == 0u);

    // Axis extremes and zero through the receiver's Normalize.
    state = State();
    state.lx = -32768;
    state.ly = 32767;
    state.rx = 0;
    state.ry = 0;
    state.lt = 0;
    state.rt = 32767;
    CHECK(StateToPad(state).lx == -1.0f);
    CHECK(StateToPad(state).ly == 1.0f);
    CHECK(StateToPad(state).rx == 0.0f);
    CHECK(StateToPad(state).ry == 0.0f);
    CHECK(StateToPad(state).lt == 0.0f);
    CHECK(StateToPad(state).rt == 1.0f);

    // Deadzones: inside or at the rim is zero, beyond is rescaled.
    state = State();
    state.lx = 8000; // 0.244 of full deflection, inside the 0.25 stick deadzone
    state.ly = 16384; // 0.5 -> (0.5 - 0.25) / 0.75
    state.rx = -8000; // inside the deadzone
    state.ry = -32768;
    state.lt = 6553; // 0.200, inside the 0.20 trigger deadzone
    state.rt = 16384; // 0.5 -> (0.5 - 0.20) / 0.80
    const PadState pad = StateToPad(state);
    CHECK(pad.lx == 0.0f);
    CHECK(pad.ly > 0.333f);
    CHECK(pad.ly < 0.334f);
    CHECK(pad.rx == 0.0f);
    CHECK(pad.ry == -1.0f);
    CHECK(pad.lt == 0.0f);
    CHECK(pad.rt > 0.374f);
    CHECK(pad.rt < 0.376f);
    CHECK(SamePad(pad, LocalPad(state)));
}

TEST_CASE("companion pad: the 16-bit sequence comparison wraps", "[companion][pad]")
{
    CHECK(SequenceNewer(1, 0));
    CHECK_FALSE(SequenceNewer(0, 0));
    CHECK_FALSE(SequenceNewer(9, 10));
    CHECK(SequenceNewer(65535, 65534));
    CHECK(SequenceNewer(0, 65535));
    CHECK(SequenceNewer(1, 65535));
    CHECK_FALSE(SequenceNewer(65535, 0));
    CHECK(SequenceNewer(0x7FFF, 0));
    CHECK_FALSE(SequenceNewer(0x8000, 0)); // exactly half the range is not newer
    CHECK_FALSE(SequenceNewer(0, 0x8000));
    CHECK(SequenceNewer(0x800A, 0x8000));
}

TEST_CASE("companion pad: the port parses, off binds and polls nothing", "[companion][pad]")
{
    PadGuard guard;
    int port = 1234;
    CHECK(ParsePort("", &port));
    CHECK(port == kDefaultPort);
    CHECK(ParsePort(nullptr, &port));
    CHECK(port == kDefaultPort);
    CHECK(ParsePort(" 50000 ", &port));
    CHECK(port == 50000);
    CHECK_FALSE(ParsePort("0", &port));
    CHECK(port == kDefaultPort);
    CHECK_FALSE(ParsePort("65536", &port));
    CHECK_FALSE(ParsePort("abc", &port));
    CHECK_FALSE(ParsePort("-1", &port));

    SetEnabled(false);
    CHECK_FALSE(Enabled());
    CHECK_FALSE(Listening());
    PadState pad;
    bool connected = true;
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    CHECK_FALSE(connected);
}

TEST_CASE("companion pad: UDP loopback pairs and applies the session, seq and timeout rules", "[companion][pad]")
{
    PadGuard guard;
    std::string token;
    int port = 0;
    REQUIRE(StartPad(&token, &port));
    Client client;

    // A wrong token gets no ack and pairs nothing.
    REQUIRE(SendHello(client, port, std::string(32, 'x'), 0x22222222u));
    LetDatagramLand();
    PadState pad;
    bool connected = true;
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    CHECK_FALSE(connected);
    std::vector<uint8_t> reply;
    CHECK_FALSE(client.Recv(&reply, 60));

    // The right token gets HELLO_ACK with the nonce and a nonzero session.
    Hello hello;
    hello.nonce = 0x0A0B0C0D;
    hello.token = token;
    std::vector<uint8_t> helloPacket;
    REQUIRE(EncodeHello(hello, &helloPacket));
    REQUIRE(client.Send(port, helloPacket));
    LetDatagramLand();
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    REQUIRE(client.Recv(&reply, 1000));
    Packet decoded;
    REQUIRE(DecodePacket(reply.data(), reply.size(), &decoded));
    CHECK(decoded.type == PacketType::HelloAck);
    CHECK(decoded.helloAck.nonce == hello.nonce);
    const uint64_t session = decoded.helloAck.session;
    REQUIRE(session != 0);

    // A STATE with another session is dropped.
    State state;
    state.session = session;
    state.seq = 10;
    state.lx = 16384;
    state.ly = -32768;
    state.rt = 32767;
    state.buttons = kButtonA | kButtonX;
    State other = state;
    other.session = session ^ 1u;
    other.seq = 1;
    REQUIRE(SendState(client, port, other));
    LetDatagramLand();
    CHECK_FALSE(PollUdpPad(&pad, &connected));

    // The first STATE is accepted and sampled again while fresh without a
    // new packet.
    REQUIRE(SendState(client, port, state));
    REQUIRE(WaitForPad(state));
    REQUIRE(PollUdpPad(&pad, &connected));
    CHECK(connected);
    const PadState expected = StateToPad(state);
    CHECK(SamePad(pad, expected));
    REQUIRE(PollUdpPad(&pad, &connected));
    CHECK(connected);
    CHECK(SamePad(pad, expected));

    // HAPTIC goes back to the source address of the newest STATE/HELLO.
    Haptic haptic;
    haptic.ackSeq = state.seq;
    haptic.motorLeft = 128;
    haptic.motorRight = 64;
    haptic.durationMs = 30;
    REQUIRE(SendHaptic(haptic));
    REQUIRE(client.Recv(&reply, 1000));
    REQUIRE(DecodePacket(reply.data(), reply.size(), &decoded));
    CHECK(decoded.type == PacketType::Haptic);
    CHECK(decoded.haptic.ackSeq == haptic.ackSeq);
    CHECK(decoded.haptic.motorLeft == haptic.motorLeft);
    CHECK(decoded.haptic.motorRight == haptic.motorRight);
    CHECK(decoded.haptic.durationMs == haptic.durationMs);

    // Older and duplicate seq values are dropped.
    State old = state;
    old.seq = 9;
    old.lx = -32768;
    REQUIRE(SendState(client, port, old));
    LetDatagramLand();
    REQUIRE(PollUdpPad(&pad, &connected));
    CHECK(pad.lx == expected.lx);
    State duplicate = state;
    duplicate.seq = 10;
    duplicate.lx = -32768;
    REQUIRE(SendState(client, port, duplicate));
    LetDatagramLand();
    REQUIRE(PollUdpPad(&pad, &connected));
    CHECK(pad.lx == expected.lx);

    // A newer seq is accepted.
    State next = state;
    next.seq = 11;
    next.lx = -32768;
    REQUIRE(SendState(client, port, next));
    REQUIRE(WaitForPad(next));

    // Wrap: re-pair to start the sequence near the top, then 65534 -> 65535
    // -> 0 -> 1 are all newer; 65535 after the wrap is old.
    Hello nearWrap = hello;
    nearWrap.nonce = 0x13572468u;
    REQUIRE(EncodeHello(nearWrap, &helloPacket));
    REQUIRE(client.Send(port, helloPacket));
    LetDatagramLand();
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    REQUIRE(client.Recv(&reply, 1000));
    REQUIRE(DecodePacket(reply.data(), reply.size(), &decoded));
    REQUIRE(decoded.type == PacketType::HelloAck);
    const uint64_t wrapSession = decoded.helloAck.session;
    State wrap = state;
    wrap.session = wrapSession;
    wrap.seq = 65534;
    wrap.lx = 30000;
    REQUIRE(SendState(client, port, wrap));
    REQUIRE(WaitForPad(wrap));
    wrap.seq = 65535;
    wrap.lx = -30000;
    REQUIRE(SendState(client, port, wrap));
    REQUIRE(WaitForPad(wrap));
    wrap.seq = 0;
    wrap.lx = 16384;
    REQUIRE(SendState(client, port, wrap));
    REQUIRE(WaitForPad(wrap));
    wrap.seq = 1;
    wrap.lx = -16384;
    REQUIRE(SendState(client, port, wrap));
    REQUIRE(WaitForPad(wrap));
    State stale = wrap;
    stale.seq = 65535;
    stale.lx = -32768;
    REQUIRE(SendState(client, port, stale));
    LetDatagramLand();
    REQUIRE(PollUdpPad(&pad, &connected));
    CHECK(SamePad(pad, StateToPad(wrap)));

    // A burst in one frame collapses to the newest packet.
    State newest = wrap;
    for (uint16_t seq = 2; seq <= 6; ++seq) {
        State burst = wrap;
        burst.seq = seq;
        burst.lx = static_cast<int16_t>(-static_cast<int>(seq) * 3000);
        newest = burst;
        REQUIRE(SendState(client, port, burst));
    }
    REQUIRE(WaitForPad(newest));
    // The 8th accepted STATE of this session (seq 5 in the burst) emitted a
    // zero-motor heartbeat; drain it before the next HELLO_ACK exchange.
    std::vector<uint8_t> heartbeat;
    REQUIRE(client.Recv(&heartbeat, 1000));
    Packet heartbeatPacket;
    REQUIRE(DecodePacket(heartbeat.data(), heartbeat.size(), &heartbeatPacket));
    CHECK(heartbeatPacket.type == PacketType::Haptic);
    CHECK(heartbeatPacket.haptic.ackSeq == 5);
    CHECK(heartbeatPacket.haptic.motorLeft == 0);
    CHECK(heartbeatPacket.haptic.motorRight == 0);
    CHECK(heartbeatPacket.haptic.durationMs == 0);

    // 250 ms without STATE disconnects; a newer STATE resumes it.
    std::this_thread::sleep_for(std::chrono::milliseconds(280));
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    CHECK_FALSE(connected);
    State resume = wrap;
    resume.seq = 7;
    resume.lx = 20000;
    REQUIRE(SendState(client, port, resume));
    REQUIRE(WaitForPad(resume));

    // A fresh HELLO assigns a new session and resets the sequence baseline.
    Hello again = hello;
    again.nonce = 0x55AA55AAu;
    REQUIRE(EncodeHello(again, &helloPacket));
    REQUIRE(client.Send(port, helloPacket));
    LetDatagramLand();
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    REQUIRE(client.Recv(&reply, 1000));
    REQUIRE(DecodePacket(reply.data(), reply.size(), &decoded));
    CHECK(decoded.type == PacketType::HelloAck);
    CHECK(decoded.helloAck.nonce == again.nonce);
    const uint64_t newSession = decoded.helloAck.session;
    CHECK(newSession != wrapSession);
    CHECK(newSession != 0);
    State oldSessionState = resume;
    oldSessionState.seq = 8;
    REQUIRE(SendState(client, port, oldSessionState));
    LetDatagramLand();
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    State newSessionState = resume;
    newSessionState.session = newSession;
    newSessionState.seq = 0;
    REQUIRE(SendState(client, port, newSessionState));
    REQUIRE(WaitForPad(newSessionState));

    // Disabled: the socket closes and nothing is polled.
    SetEnabled(false);
    CHECK_FALSE(Enabled());
    CHECK_FALSE(Listening());
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    CHECK_FALSE(connected);
}

TEST_CASE("companion pad: every 8th accepted STATE sends a heartbeat and pins the peer", "[companion][pad]")
{
    PadGuard guard;
    g_observedHaptics.clear();
    SetHapticObserverForTest(&ObserveHaptic);
    std::string token;
    int port = 0;
    REQUIRE(StartPad(&token, &port));
    Client client;
    uint64_t session = 0;
    REQUIRE(Pair(client, port, token, &session));

    // No pulse before a STATE has been accepted.
    CHECK_FALSE(EmitPulse(120, 120, 25));

    State state;
    state.session = session;
    for (uint16_t seq = 1; seq <= 7; ++seq) {
        state.seq = seq;
        state.lx = (seq & 1) ? 32767 : -32768;
        REQUIRE(SendState(client, port, state));
        REQUIRE(WaitForPad(state));
        std::vector<uint8_t> extra;
        CHECK_FALSE(client.Recv(&extra, 25));
    }
    CHECK(g_observedHaptics.empty());

    // The 8th accepted STATE gets a 16-byte zero-motor HAPTIC heartbeat whose
    // ack_seq is the newest accepted STATE seq.
    state.seq = 8;
    state.lx = -30000;
    REQUIRE(SendState(client, port, state));
    REQUIRE(WaitForPad(state));
    std::vector<uint8_t> reply;
    REQUIRE(client.Recv(&reply, 1000));
    Packet decoded;
    REQUIRE(DecodePacket(reply.data(), reply.size(), &decoded));
    CHECK(decoded.type == PacketType::Haptic);
    CHECK(decoded.haptic.ackSeq == 8);
    CHECK(decoded.haptic.motorLeft == 0);
    CHECK(decoded.haptic.motorRight == 0);
    CHECK(decoded.haptic.durationMs == 0);
    REQUIRE(g_observedHaptics.size() == 1);
    CHECK(g_observedHaptics.back().ackSeq == 8);
    CHECK(g_observedHaptics.back().motorLeft == 0);
    CHECK(g_observedHaptics.back().motorRight == 0);
    CHECK(g_observedHaptics.back().durationMs == 0);

    // Haptic emit seam: EmitPulse sends ack_seq = last accepted seq while a
    // paired pad is connected, and the observer sees it.
    REQUIRE(EmitPulse(200, 100, 30));
    REQUIRE(client.Recv(&reply, 1000));
    REQUIRE(DecodePacket(reply.data(), reply.size(), &decoded));
    CHECK(decoded.type == PacketType::Haptic);
    CHECK(decoded.haptic.ackSeq == 8);
    CHECK(decoded.haptic.motorLeft == 200);
    CHECK(decoded.haptic.motorRight == 100);
    CHECK(decoded.haptic.durationMs == 30);
    REQUIRE(g_observedHaptics.size() == 2);

    // Peer pinning (P2-4): a STATE from a different source address with the
    // same session and a newer seq is ignored while the pinned peer is fresh.
    Client spoof;
    State forged = state;
    forged.seq = 50;
    forged.lx = 20000;
    REQUIRE(SendState(spoof, port, forged));
    LetDatagramLand();
    PadState pad;
    bool connected = false;
    REQUIRE(PollUdpPad(&pad, &connected));
    CHECK(connected);
    CHECK(pad.lx == StateToPad(state).lx);
    // The pinned peer keeps working.
    state.seq = 9;
    state.lx = 20000;
    REQUIRE(SendState(client, port, state));
    REQUIRE(WaitForPad(state));
}

TEST_CASE("companion pad: PollUdpPad and StepTest match the local SDL pad for the same raw values", "[companion][pad]")
{
    PadGuard guard;
    std::string token;
    int port = 0;
    REQUIRE(StartPad(&token, &port));
    Client client;
    uint64_t session = 0;
    REQUIRE(Pair(client, port, token, &session));

    uint16_t seq = 0;
    auto sendAndPoll = [&](State state, PadState* out) {
        state.session = session;
        state.seq = ++seq;
        REQUIRE(SendState(client, port, state));
        REQUIRE(WaitForPad(state));
        bool connected = false;
        REQUIRE(PollUdpPad(out, &connected));
        REQUIRE(connected);
    };

    // A sequence covering tactical, drive, menu-off-world, shoulders/chord,
    // triggers and buttons; every UDP frame is fed through both mappers.
    Mapper udpMapper;
    Mapper localMapper;
    World world = BaseWorld();
    const State frames[] = {
        { 0, 0, 0, 32767, -16384, 5000, -29000, 16384, 6553, 0, 0 },
        { 0, 0, kButtonA, 32767, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, kButtonA | kButtonBack, 32767, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, kButtonA, -32768, 12000, 0, 0, 32767, 0, 0, 0 },
        { 0, 0, kButtonA, 32767, 0, 0, 0, 0, 32767, 0, 0 },
        { 0, 0, kButtonLb | kButtonRb, 32767, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, kButtonB | kButtonX | kButtonY, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, kButtonDpadUp | kButtonDpadRight, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, kButtonLs, 12000, -12000, 0, 0, 0, 0, 0, 0 },
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    };
    for (size_t i = 0; i < sizeof(frames) / sizeof(frames[0]); ++i) {
        world.worldActive = i != 4 && i != 6;
        PadState udpPad;
        sendAndPoll(frames[i], &udpPad);
        const PadState localPad = LocalPad(frames[i]);
        REQUIRE(SamePad(udpPad, localPad));
        REQUIRE(SamePad(udpPad, StateToPad(frames[i])));
        const Output udpOut = udpMapper.Update(udpPad, 0.05f, world);
        const Output localOut = localMapper.Update(localPad, 0.05f, world);
        CheckSameOutput(udpOut, localOut);
        if (!world.worldActive)
            CHECK(udpOut.mode == Mode::Tactical);
    }

    // The StepTest seam publishes the same cursor and synthetic keys as a
    // local pad fed the same raw values.
    platform::gamepad::SetEnabled(false);
    platform::gamepad::SetEnabled(true);
    World plain = BaseWorld();
    plain.partySize = 1;
    State move;
    move.lx = 32767;
    PadState udpPad;
    sendAndPoll(move, &udpPad);
    platform::gamepad::StepTest(udpPad, 0.1f, plain);
    POINT point = { -1, -1 };
    REQUIRE(platform::gamepad::VirtualCursor(&point));
    CHECK(point.x == 480);
    CHECK(point.y == 300);
    Mapper reference;
    const Output referenceOut = reference.Update(LocalPad(move), 0.1f, plain);
    CHECK(referenceOut.cursorOwned);
    CHECK(referenceOut.cursorX == point.x);
    CHECK(referenceOut.cursorY == point.y);

    State press;
    press.buttons = kButtonA;
    sendAndPoll(press, &udpPad);
    platform::gamepad::StepTest(udpPad, 0.016f, plain);
    CHECK(GetAsyncKeyState(VK_LBUTTON) == -32767);
}

TEST_CASE("companion pad: back-paddle bits 14 and 15 feed the same radial wheels as local paddles", "[companion][pad]")
{
    using platform::gamepad::Wheel;

    // Wire bits: 14 is the left back paddle, 15 the right.
    CHECK(kButtonPaddleLeft == (1u << 14));
    CHECK(kButtonPaddleRight == (1u << 15));

    State wire;
    wire.session = 0x0102030405060708ull;
    wire.buttons = kButtonPaddleLeft | kButtonPaddleRight;
    std::vector<uint8_t> bytes;
    REQUIRE(EncodeState(wire, &bytes));
    REQUIRE(bytes.size() == kStateSize);
    Packet decoded;
    REQUIRE(DecodePacket(bytes.data(), bytes.size(), &decoded));
    CHECK(decoded.type == PacketType::State);
    CHECK((decoded.state.buttons & kButtonPaddleLeft) != 0);
    CHECK((decoded.state.buttons & kButtonPaddleRight) != 0);
    const PadState both = StateToPad(decoded.state);
    CHECK(both.paddleLeft);
    CHECK(both.paddleRight);
    CHECK(PadStateButtons(both) == (kButtonPaddleLeft | kButtonPaddleRight));

    PadGuard guard;
    std::string token;
    int port = 0;
    REQUIRE(StartPad(&token, &port));
    Client client;
    uint64_t session = 0;
    REQUIRE(Pair(client, port, token, &session));

    World world = BaseWorld();
    Mapper udpMapper;
    Mapper localMapper;
    uint16_t seq = 0;
    auto sendAndPoll = [&](uint32_t buttons, int16_t lx) {
        State state;
        state.session = session;
        state.seq = ++seq;
        state.buttons = buttons;
        state.lx = lx;
        PadState udpPad;
        REQUIRE(SendState(client, port, state));
        REQUIRE(WaitForPad(state));
        bool connected = false;
        REQUIRE(PollUdpPad(&udpPad, &connected));
        REQUIRE(connected);
        return udpPad;
    };
    auto local = [&](bool left, bool right, int16_t lx) {
        PadState pad;
        pad.paddleLeft = left;
        pad.paddleRight = right;
        pad.lx = lx > 0 ? 1.0f : (lx < 0 ? -1.0f : 0.0f);
        return pad;
    };

    // Left back paddle (bit 14): hold opens the quick-action wheel, stick
    // right picks SPECIAL, release confirms it, exactly like the local pad.
    PadState udpPad = sendAndPoll(kButtonPaddleLeft, 0);
    Output out = udpMapper.Update(udpPad, 0.016f, world);
    Output reference = localMapper.Update(local(true, false, 0), 0.016f, world);
    CHECK(out.radial == Wheel::QuickAction);
    CHECK(out.wheelSelection == -1);
    CHECK(out.keys.empty());
    CheckSameOutput(out, reference);

    udpPad = sendAndPoll(kButtonPaddleLeft, 32767);
    out = udpMapper.Update(udpPad, 0.016f, world);
    reference = localMapper.Update(local(true, false, 32767), 0.016f, world);
    CHECK(out.radial == Wheel::QuickAction);
    CHECK(out.wheelSelection == 2);
    CheckSameOutput(out, reference);

    udpPad = sendAndPoll(0, 0);
    out = udpMapper.Update(udpPad, 0.2f, world);
    reference = localMapper.Update(local(false, false, 0), 0.2f, world);
    CHECK(out.radial == Wheel::None);
    CHECK(out.keys.size() == 1);
    CHECK(out.keys[0].vk == 'V');
    CheckSameOutput(out, reference);

    // Right back paddle (bit 15): hold opens the screen wheel, stick right
    // picks JOURNAL, release confirms it.
    udpMapper = Mapper();
    localMapper = Mapper();
    udpPad = sendAndPoll(kButtonPaddleRight, 0);
    out = udpMapper.Update(udpPad, 0.016f, world);
    reference = localMapper.Update(local(false, true, 0), 0.016f, world);
    CHECK(out.radial == Wheel::Screen);
    CheckSameOutput(out, reference);

    udpPad = sendAndPoll(kButtonPaddleRight, 32767);
    out = udpMapper.Update(udpPad, 0.016f, world);
    reference = localMapper.Update(local(false, true, 32767), 0.016f, world);
    CHECK(out.radial == Wheel::Screen);
    CHECK(out.wheelSelection == 2);
    CheckSameOutput(out, reference);

    udpPad = sendAndPoll(0, 0);
    out = udpMapper.Update(udpPad, 0.2f, world);
    reference = localMapper.Update(local(false, false, 0), 0.2f, world);
    CHECK(out.radial == Wheel::None);
    CHECK(out.keys.size() == 1);
    CHECK(out.keys[0].vk == 'J');
    CheckSameOutput(out, reference);
}

TEST_CASE("companion pad: a UDP pad acts on the world screen, nothing in replay, and times out like an unplugged pad", "[companion][pad][data]")
{
    if (engine_world::DataDir() == nullptr) {
        SKIP("[iwd2r-skip] IWD2_DATA unset");
    }
    std::string error;
    REQUIRE(engine_world::StartEngine(error));
    INFO(error);
    engine_world::FramePump framePump;
    std::vector<BYTE> cre = engine_world::FinishedCharacter();
    if (cre.empty()) {
        SKIP("[iwd2r-skip] no CHR V2.2 file in the Characters folder");
    }
    CGameSprite* sprite = engine_world::NewGameInStartArea(cre);
    REQUIRE(sprite != NULL);

    PadGuard guard;
    platform::gamepad::SetEnabled(true);
    std::string token;
    int port = 0;
    REQUIRE(StartPad(&token, &port));
    Client client;
    uint64_t session = 0;
    REQUIRE(Pair(client, port, token, &session));
    uint16_t seq = 0;
    auto sendState = [&](uint32_t buttons, int16_t lx) {
        State state;
        state.session = session;
        state.seq = ++seq;
        state.buttons = buttons;
        state.lx = lx;
        REQUIRE(SendState(client, port, state));
        LetDatagramLand();
    };

    // World screen: the UDP pad's stick and A button reach the engine's own
    // input poll.
    sendState(kButtonA, 32767);
    platform::gamepad::Pump();
    POINT point = { -1, -1 };
    CHECK(platform::gamepad::VirtualCursor(&point));
    CHECK(GetAsyncKeyState(VK_LBUTTON) == -32767);

    // The Clean HUD chord through the UDP pad taps the engine's H.
    sendState(kButtonLb | kButtonRb, 0);
    platform::gamepad::Pump();
    CHECK(GetAsyncKeyState('H') == -32767);

    // 250 ms without STATE is the unplugged-pad transition: virtual input and
    // the overlay go inactive.
    std::this_thread::sleep_for(std::chrono::milliseconds(280));
    platform::gamepad::Pump();
    CHECK_FALSE(platform::gamepad::VirtualCursor(&point));
    CHECK(GetAsyncKeyState('H') == 0);
    CHECK(GetAsyncKeyState(VK_LBUTTON) == 0);
    platform::gamepad::OverlayView overlay;
    platform::gamepad::OverlayViewSnapshot(&overlay);
    CHECK_FALSE(overlay.active);

    // A fresh STATE resumes the pad.
    sendState(0, 32767);
    platform::gamepad::Pump();
    CHECK(platform::gamepad::VirtualCursor(&point));

    // Drive mode is entered on the world screen, then the options screen is
    // made the active engine: the UDP pad still moves the cursor (P2's menu
    // behaviour) but the drive-mode ground click does not fire.
    platform::gamepad::SetEnabled(false);
    platform::gamepad::SetEnabled(true);
    sendState(kButtonBack, 0);
    platform::gamepad::Pump();
    sendState(0, 0);
    platform::gamepad::Pump();
    CBaldurEngine* previous = g_pBaldurChitin->GetActiveEngine();
    CBaldurEngine* options = g_pBaldurChitin->m_pEngineOptions;
    REQUIRE(options != NULL);
    g_pBaldurChitin->pActiveEngine = options;
    sendState(0, 32767);
    platform::gamepad::Pump();
    platform::gamepad::Pump();
    CHECK(platform::gamepad::VirtualCursor(&point));
    CHECK(GetAsyncKeyState(VK_LBUTTON) == 0);
    g_pBaldurChitin->pActiveEngine = previous;

    // Replay: nothing binds and nothing is polled.
    platform::replay::SetActiveForTest(1);
    sendState(kButtonA, 32767);
    platform::gamepad::PadState pad;
    bool connected = true;
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    CHECK_FALSE(connected);
    platform::gamepad::Pump();
    CHECK_FALSE(platform::gamepad::VirtualCursor(&point));
    CHECK(GetAsyncKeyState(VK_LBUTTON) == 0);
    SetEnabled(false);
    ResetForTest();
    SetPort(0);
    SetEnabled(true);
    CHECK_FALSE(Enabled());
    CHECK_FALSE(Listening());
    CHECK_FALSE(PollUdpPad(&pad, &connected));
    platform::replay::SetActiveForTest(-1);
}
