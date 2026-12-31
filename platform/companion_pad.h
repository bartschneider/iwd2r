// Internal: the companion UDP gamepad transport (issue #384 P4a, design
// docs/superpowers/specs/2026-12-29-controller-companion-p4-design.md 4).
//
// The Android handheld's pad is another source of gamepad::PadState. This
// module owns the fixed little-endian wire codec and one UDP socket bound to
// 127.0.0.1 on Companion Pad Port (default 48621), enabled by
// [Program Options] Companion=on and Companion Pad=on (default off). Off, or
// in the replay mode, nothing binds and nothing is polled.
//
// Wire format: an 8-byte header on every packet - magic "IWDP" (0x50445749
// little-endian), version 1, type (1 STATE, 2 HAPTIC, 3 HELLO, 4 HELLO_ACK),
// reserved uint16 zero. All fields little-endian; sizes are fixed:
//   HELLO      44 bytes: header, uint32 nonce, 32-byte ASCII token (the P3
//                        hex token). Pad -> PC.
//   HELLO_ACK  20 bytes: header, nonce, uint64 session. PC -> pad. A wrong
//                        token gets no ack.
//   STATE      38 bytes: header, uint64 session, uint16 seq, uint32 buttons,
//                        int16 lx, ly, rx, ry, uint16 lt, rt, pad, reserved.
//                        Pad -> PC. Buttons: bit 0 A, 1 B, 2 X, 3 Y, 4 LB,
//                        5 RB, 6 Back, 7 Start, 8 LS, 9 RS, 10 D-pad up,
//                        11 down, 12 left, 13 right, 14 left back paddle
//                        (M1), 15 right back paddle (M2); 16..31 zero.
//   HAPTIC     16 bytes: header, uint16 ack_seq, uint8 motor_left,
//                        motor_right, uint16 duration_ms, uint16 reserved.
//                        PC -> pad. The PC sends a zero-motor heartbeat
//                        (ack_seq = newest accepted STATE seq) on every 8th
//                        accepted STATE (~133 ms at 60 Hz) so the Android
//                        shell can detect a PC restart or Wi-Fi drop, and
//                        best-effort pulses for targeting confirm/cancel/cast
//                        and combat damage while a paired pad is connected.
//                        No retransmission and no ack.
//
// Receiver rules: newest seq wins (16-bit wrap comparison), older and
// duplicate packets are dropped; STATE must carry the current session; the
// newest STATE is sampled once per gamepad::Pump (jitter collapses to the
// newest); 250 ms without STATE marks the pad disconnected, the same
// transition as unplugging the SDL pad; replies and haptics go to the pinned
// HELLO source address (a STATE from another source is ignored until the
// idle timeout, then re-pins). Axes run through gamepad::Normalize on receive
// so a true SDL pad and a UDP pad with the same raw values give the same
// PadState.
#pragma once

#include "platform/gamepad.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace platform::companion_pad {

constexpr int kDefaultPort = 48621;
constexpr uint32_t kMagic = 0x50445749u; // "IWDP" on the wire (I W D P)
constexpr uint8_t kVersion = 1;
constexpr int kTimeoutMs = 250;

constexpr size_t kHeaderSize = 8;
constexpr size_t kHelloSize = 44;
constexpr size_t kHelloAckSize = 20;
constexpr size_t kStateSize = 38;
constexpr size_t kHapticSize = 16;

enum class PacketType : uint8_t {
    State = 1,
    Haptic = 2,
    Hello = 3,
    HelloAck = 4,
};

// STATE button bits, in PadState order.
constexpr uint32_t kButtonA = 1u << 0;
constexpr uint32_t kButtonB = 1u << 1;
constexpr uint32_t kButtonX = 1u << 2;
constexpr uint32_t kButtonY = 1u << 3;
constexpr uint32_t kButtonLb = 1u << 4;
constexpr uint32_t kButtonRb = 1u << 5;
constexpr uint32_t kButtonBack = 1u << 6;
constexpr uint32_t kButtonStart = 1u << 7;
constexpr uint32_t kButtonLs = 1u << 8;
constexpr uint32_t kButtonRs = 1u << 9;
constexpr uint32_t kButtonDpadUp = 1u << 10;
constexpr uint32_t kButtonDpadDown = 1u << 11;
constexpr uint32_t kButtonDpadLeft = 1u << 12;
constexpr uint32_t kButtonDpadRight = 1u << 13;
constexpr uint32_t kButtonPaddleLeft = 1u << 14;
constexpr uint32_t kButtonPaddleRight = 1u << 15;

struct State {
    uint64_t session = 0;
    uint16_t seq = 0;
    uint32_t buttons = 0;
    int16_t lx = 0;
    int16_t ly = 0;
    int16_t rx = 0;
    int16_t ry = 0;
    uint16_t lt = 0;
    uint16_t rt = 0;
    uint16_t pad = 0;
    uint16_t reserved = 0;
};

struct Hello {
    uint32_t nonce = 0;
    std::string token; // exactly 32 ASCII bytes
};

struct HelloAck {
    uint32_t nonce = 0;
    uint64_t session = 0;
};

struct Haptic {
    uint16_t ackSeq = 0;
    uint8_t motorLeft = 0;
    uint8_t motorRight = 0;
    uint16_t durationMs = 0;
    uint16_t reserved = 0;
};

struct Packet {
    PacketType type = PacketType::State;
    State state;
    Hello hello;
    HelloAck helloAck;
    Haptic haptic;
};

// Pure encode: fills out with the complete packet. False for a HELLO whose
// token is not exactly 32 bytes.
bool EncodeState(const State& state, std::vector<uint8_t>* out);
bool EncodeHaptic(const Haptic& haptic, std::vector<uint8_t>* out);
bool EncodeHello(const Hello& hello, std::vector<uint8_t>* out);
bool EncodeHelloAck(const HelloAck& helloAck, std::vector<uint8_t>* out);

// Pure decode: accepts only a complete, well-formed packet of a known type,
// version 1 and the exact fixed size; fills out on success.
bool DecodePacket(const uint8_t* data, size_t size, Packet* out);

// The button mask for a normalized PadState (the 16 bits above).
uint32_t PadStateButtons(const gamepad::PadState& pad);

// Applies gamepad::Normalize to the raw axes and triggers and sets the button
// bits: the receiver's PadState for a STATE. Pure.
gamepad::PadState StateToPad(const State& state);

// 16-bit wrapping sequence comparison: true when seq is newer than last.
bool SequenceNewer(uint16_t seq, uint16_t last);

// [Program Options] Companion Pad Port: a decimal port 1..65535. Empty or
// null means the default (kDefaultPort). False (and *port = kDefaultPort) for
// anything invalid.
bool ParsePort(const char* text, int* port);

// The socket. SetPort and SetEnabled are called once from src/main.cpp before
// the engine starts; tests may flip them between cases. SetEnabled(true)
// binds 127.0.0.1 on the configured port (0 asks the OS for a free port) and
// does nothing in the replay mode.
void SetPort(int port);
int Port();
void SetEnabled(bool enabled);
bool Enabled();
bool Listening();
int BoundPort();

// Called on the main thread once per gamepad::Pump: drains the socket (newest
// STATE wins, handles HELLO) and yields the newest normalized PadState when a
// paired pad is fresh (a STATE within 250 ms). Returns true then and sets
// *connected = true; false otherwise (with *connected = false). Off or in
// the replay mode nothing is polled.
bool PollUdpPad(gamepad::PadState* pad, bool* connected);

// Sends one HAPTIC packet to the pinned peer that sent HELLO. Best effort.
bool SendHaptic(const Haptic& haptic);

// Sends a pulse HAPTIC (ack_seq = newest accepted STATE seq, motor values
// 0..255, duration_ms) only while a paired pad is connected and fresh.
// Best effort; false when no pad is connected.
bool EmitPulse(uint8_t motorLeft, uint8_t motorRight, uint16_t durationMs);

// Tests only: observes every HAPTIC packet emitted through SendHaptic (the
// 8th-STATE heartbeat and pulses) before the socket send. nullptr clears.
using HapticObserver = void (*)(const Haptic& haptic);
void SetHapticObserverForTest(HapticObserver observer);

// Tests only: forget pairing, sequence and liveness state (keeps the socket).
void ResetForTest();

} // namespace platform::companion_pad
