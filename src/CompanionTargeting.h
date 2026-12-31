// The companion's touch-to-TV targeting handoff (issue #384 P4a, design
// section 5). The pure half (Machine, CheckArm) has no engine dependency so
// the tests can exercise every transition and refusal without game data; the
// engine half arms the TV's own cursor state through CGameSprite's public
// ready functions under EnginePause, observes casts/cancels on the main
// thread, and fills Snapshot::targeting.
#pragma once

#include "platform/companion.h"

#include <string>

namespace companion_targeting {

// Idle -> Armed -> Aiming -> Idle (cast, cancel, screen change or caster
// death). A new target_arm replaces an armed one (NewArm -> Armed).
enum class Phase {
    Idle,
    Armed,
    Aiming,
};

enum class Event {
    Arm,
    Aim,
    Cast,
    Cancel,
    ScreenChanged,
    CasterDied,
    NewArm,
};

class Machine {
public:
    Phase phase() const { return phase_; }
    bool armed() const { return phase_ != Phase::Idle; }
    bool aiming() const { return phase_ == Phase::Aiming; }
    Phase Apply(Event event);
    void Reset() { phase_ = Phase::Idle; }

private:
    Phase phase_ = Phase::Idle;
};

// What the engine found when an arm request arrived. CheckArm returns the
// command error code (empty when arming is allowed): not_world / not_ready
// carry HTTP 409, the rest are engine-level refusals (200, ok:false).
struct ArmCheck {
    bool worldActive = false;
    int engineState = 0;
    bool casterPresent = false;
    bool casterAlive = false;
    bool abilityKnown = false;
    bool abilityTargeted = false;
};

std::string CheckArm(const ArmCheck& check, int* httpStatus);

// ---- Engine side (src/CompanionTargeting.cpp, main thread) -----------------

// Arm the TV cursor for one party member's spell or item. On success returns
// 200 with *code and *message empty; on refusal sets *code and *message and
// returns the HTTP status (409 for not_world/not_ready, 200 otherwise).
int ArmFromCommand(const platform::companion::Command& command, std::string* code, std::string* message);

// Cancel an armed request (target_cancel): resets the engine's aiming state
// like Escape and clears the record. Always 200 with empty code.
int CancelFromCommand(const platform::companion::Command& command, std::string* code, std::string* message);

// Engine-side reset for tests: forget the armed record without touching the
// engine's screen state.
void ResetForTest();

// Tests only: sets an armed record through the same lock the engine-side
// arm/cancel path uses, so a concurrent Read stress test does not need the
// game data. Fills member, name, icon and targetType.
void SetArmedForTest(const platform::companion::Targeting& targeting);

// Called once per companion Pump: clears the record in replay, and otherwise
// observes the engine (cast, cancel, screen change, caster death).
void Tick(bool replay);

// Fills the snapshot's targeting section (idle when nothing is armed).
void Read(platform::companion::Targeting* out);

// The registered command handler entry point (platform::companion::CommandHandler).
platform::companion::CommandReply HandleCommand(const platform::companion::Command& command);

} // namespace companion_targeting
