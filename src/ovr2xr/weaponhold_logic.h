// weaponhold_logic.h - the hold after a throw: the hands stay empty after a thrown (non-rope) melee weapon until a catch, a manual
// swap or a load (Jay 2026-12-11: "If a weapon has been thrown, the hands stay empty until a catch (which would be the same weapon
// equipped) or a weapon is swapped manually"; trace docs/traces/20261211_1250_grip_speed_and_throw_hold.md). Pure logic, no
// Windows: weaponhold.cpp classifies each call of the game's quick-slot select +BD6F60 by its return address and asks this object
// before and after the call. Unit tests: src_beta/src/tests/weaponhold_logic_test.cpp. NOT thread-safe - the caller locks.
#pragma once

namespace dlvr {
namespace whold {

// After a throw is accepted, the game's own removal of the thrown item (end of state 18, +DB1D10 :429-437: ~850 ms one-handed,
// ~1980 ms two-handed) must come within this window, or the arm lapses (named). Matches the catch's in-air backstop.
constexpr double kArmMs = 3000.0;

enum class Caller {
    Other,     // anything not below: the wheel / tap / next-slot / input handler, loads, our own catch select - PASSED
    Removal,   // the item-removed observer +BD23B0 and its quick-slot correction +BD7280 - the auto-draw after a removal
    Restore,   // the 11 TrySelectCurrentQuickslot sites (a controller's Stop etc. giving the current slot back)
};

enum class Ev {
    None,
    HoldOn,       // the throw's removal: its auto-draw refused, the hands stay empty from here
    Refused,      // a Removal / Restore select refused while held
    HoldEnded,    // an Other select that selected - a catch, a manual swap or a load: the hold is over
    ArmExpired,   // no removal within kArmMs of the throw
};

struct Verdict {
    bool callOriginal = true;
    Ev   ev = Ev::None;
};

inline const char* CallerName(Caller c)
{
    switch (c) {
    case Caller::Removal: return "REMOVAL (+BD23B0 / +BD7280, the auto-draw after an item leaves the inventory)";
    case Caller::Restore: return "RESTORE (a TrySelectCurrentQuickslot site)";
    default:              return "OTHER";
    }
}

class Hold {
public:
    // A non-rope throw was accepted at tMs.
    void Arm(double tMs)
    {
        armed_ = true;
        armMs_ = tMs;
        expiredUnsaid_ = false;
    }

    // Before a select call. handEmpty = hand 0's selected reference holds no item right now (the removal observer clears it when
    // the removed item was the one in the hand - corpus 00BD23B0 :125-127, +BC3180(p, 0, hand) is 1 for a null item).
    Verdict Before(double tMs, Caller c, bool handEmpty)
    {
        Verdict v;
        if (on_) {
            if (c != Caller::Other) {
                v.callOriginal = false;
                v.ev = Ev::Refused;
            }
            return v;
        }
        if (armed_ && tMs - armMs_ > kArmMs) {
            armed_ = false;
            expiredUnsaid_ = true;
        }
        if (armed_ && c == Caller::Removal && handEmpty) {
            armed_ = false;
            on_ = true;
            v.callOriginal = false;
            v.ev = Ev::HoldOn;
        }
        return v;
    }

    // After a select call that was passed through. selected = the game's own return value (1 = it selected).
    Ev After(Caller c, bool selected)
    {
        if (on_ && c == Caller::Other && selected) {
            on_ = false;
            return Ev::HoldEnded;
        }
        return Ev::None;
    }

    // Once a second: the arm's lapse is said once (here, or after Before noticed it).
    Ev Tick(double tMs)
    {
        if (armed_ && tMs - armMs_ > kArmMs) {
            armed_ = false;
            expiredUnsaid_ = true;
        }
        if (expiredUnsaid_) {
            expiredUnsaid_ = false;
            return Ev::ArmExpired;
        }
        return Ev::None;
    }

    // The switch went off: nothing is held or armed.
    void Clear()
    {
        armed_ = false;
        on_ = false;
        expiredUnsaid_ = false;
    }

    bool On() const { return on_; }
    bool Armed() const { return armed_; }

private:
    bool   armed_ = false;
    bool   on_ = false;
    bool   expiredUnsaid_ = false;
    double armMs_ = 0.0;
};

}  // namespace whold
}  // namespace dlvr
