// weaponhold_logic_test.cpp - the hold after a throw (trace docs/traces/20261211_1250_grip_speed_and_throw_hold.md).
// Compiled alone with cl (memory unit-tests-compile-with-cl): runtest.bat weaponhold_logic_test
#include "weaponhold_logic.h"

#include <cstdio>

using namespace dlvr::whold;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

// Armed at t=0, the removal handler's select at ~850 ms with the hand already cleared: the hold starts and that select is refused.
static Hold Held()
{
    Hold h;
    h.Arm(0.0);
    const Verdict v = h.Before(850.0, Caller::Removal, true);
    CHECK(!v.callOriginal);
    CHECK(v.ev == Ev::HoldOn);
    CHECK(h.On());
    CHECK(!h.Armed());
    return h;
}

static void Removal_ArmedHandEmpty_HoldsAndRefuses() { Held(); }

static void Removal_NotArmed_Passes()
{
    Hold h;
    const Verdict v = h.Before(850.0, Caller::Removal, true);
    CHECK(v.callOriginal);
    CHECK(v.ev == Ev::None);
    CHECK(!h.On());
}

static void Removal_ArmedHandStillHolds_Passes()
{
    // Another item removed while the thrown weapon is still in the hand: not the throw's removal.
    Hold h;
    h.Arm(0.0);
    const Verdict v = h.Before(300.0, Caller::Removal, false);
    CHECK(v.callOriginal);
    CHECK(!h.On());
    CHECK(h.Armed());   // still waiting for the throw's own removal
}

static void Removal_AfterArmWindow_Passes()
{
    Hold h;
    h.Arm(0.0);
    const Verdict v = h.Before(kArmMs + 1.0, Caller::Removal, true);
    CHECK(v.callOriginal);
    CHECK(!h.On());
    CHECK(!h.Armed());
    CHECK(h.Tick(kArmMs + 2.0) == Ev::ArmExpired);   // said once, by the tick
    CHECK(h.Tick(kArmMs + 3.0) == Ev::None);
}

static void Tick_ExpiresArmOnce()
{
    Hold h;
    h.Arm(100.0);
    CHECK(h.Tick(100.0 + kArmMs) == Ev::None);       // the window's edge still counts
    CHECK(h.Tick(100.0 + kArmMs + 1.0) == Ev::ArmExpired);
    CHECK(h.Tick(100.0 + kArmMs + 2.0) == Ev::None);
    CHECK(!h.Armed());
}

static void Held_SecondRemovalSelectRefused()
{
    Hold h = Held();
    const Verdict v = h.Before(851.0, Caller::Removal, true);   // +BD23B0:187 after +BD7280:54
    CHECK(!v.callOriginal);
    CHECK(v.ev == Ev::Refused);
    CHECK(h.On());
}

static void Held_RestoreRefused()
{
    Hold h = Held();
    const Verdict v = h.Before(60000.0, Caller::Restore, true);   // a lockpick's Stop a minute later
    CHECK(!v.callOriginal);
    CHECK(v.ev == Ev::Refused);
    CHECK(h.On());
}

static void Held_OtherSelected_EndsHold()
{
    Hold h = Held();
    const Verdict v = h.Before(5000.0, Caller::Other, true);     // a wheel pick / a catch's select
    CHECK(v.callOriginal);
    CHECK(h.After(Caller::Other, true) == Ev::HoldEnded);
    CHECK(!h.On());
    const Verdict r = h.Before(6000.0, Caller::Restore, false);  // restores pass again
    CHECK(r.callOriginal);
}

static void Held_OtherNotSelected_KeepsHold()
{
    Hold h = Held();
    const Verdict v = h.Before(5000.0, Caller::Other, true);
    CHECK(v.callOriginal);
    CHECK(h.After(Caller::Other, false) == Ev::None);            // the game refused it - still empty
    CHECK(h.On());
}

static void NotHeld_RestorePasses()
{
    Hold h;
    h.Arm(0.0);
    const Verdict v = h.Before(400.0, Caller::Restore, true);    // armed only: a restore is not the removal
    CHECK(v.callOriginal);
    CHECK(v.ev == Ev::None);
    CHECK(!h.On());
    CHECK(h.Armed());
}

static void After_NotHeld_IsNone()
{
    Hold h;
    CHECK(h.After(Caller::Other, true) == Ev::None);
}

static void Clear_EndsEverything()
{
    Hold h = Held();
    h.Arm(900.0);
    h.Clear();
    CHECK(!h.On());
    CHECK(!h.Armed());
    const Verdict v = h.Before(901.0, Caller::Removal, true);
    CHECK(v.callOriginal);
}

static void CallerNames()
{
    CHECK(CallerName(Caller::Other)[0] != '\0');
    CHECK(CallerName(Caller::Removal)[0] != '\0');
    CHECK(CallerName(Caller::Restore)[0] != '\0');
}

int main()
{
    Removal_ArmedHandEmpty_HoldsAndRefuses();
    Removal_NotArmed_Passes();
    Removal_ArmedHandStillHolds_Passes();
    Removal_AfterArmWindow_Passes();
    Tick_ExpiresArmOnce();
    Held_SecondRemovalSelectRefused();
    Held_RestoreRefused();
    Held_OtherSelected_EndsHold();
    Held_OtherNotSelected_KeepsHold();
    NotHeld_RestorePasses();
    After_NotHeld_IsNone();
    Clear_EndsEverything();
    CallerNames();
    std::printf("weaponhold_logic_test: %s: %d failure(s)\n", g_fail ? "FAILED" : "PASSED", g_fail);
    return g_fail;
}
