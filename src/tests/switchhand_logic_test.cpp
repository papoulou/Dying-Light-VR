// switchhand_logic_test.cpp - unit tests for switchhand_logic.h (plan docs/superpowers/plans/2026-12-09-lever-and-safezone-switch-by-hand.md
// Task 4; trace docs/traces/20261209_1435_switch_hand.md). Standalone: cl /nologo /EHsc /W4 /std:c++17 /I <tree>\src\ovr2xr
// switchhand_logic_test.cpp. Prints "switchhand_logic_test: N failure(s)" and exits N. Rows: switch_hinge_table.inc (OUR data,
// tools/switch_hinge_table.py). Angles in double where computed (memory test-angles-in-double). Each deliberate-miss variant asks for a
// WRONG value and passes only if the function's answer differs from it.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "switchhand_logic.h"

namespace sh = dlvr::switchhand;

static int g_fail = 0;
static void Check(bool ok, const char* what)
{
    if (!ok) { ++g_fail; std::printf("FAIL: %s\n", what); }
}

// (1) ActionFor: 4 -> 14 (TurnOn), 3 -> 15 (TurnOff), anything else -1
static void TestActionFor()
{
    Check(sh::ActionFor(4) == 14, "ActionFor(4) == 14");
    Check(sh::ActionFor(3) == 15, "ActionFor(3) == 15");
    Check(sh::ActionFor(2) == -1 && sh::ActionFor(0) == -1 && sh::ActionFor(-1) == -1, "ActionFor(other) == -1");
    Check(sh::ActionFor(4) != 15, "ActionFor deliberate miss (4 is not TurnOff)");
}

// (2) EndDeg: OFF -> 0, ON -> onDeg (both signs)
static void TestEndDeg()
{
    Check(sh::EndDeg(4, 165.f) == 0.f && sh::EndDeg(3, 165.f) == 165.f, "EndDeg +165");
    Check(sh::EndDeg(4, -115.f) == 0.f && sh::EndDeg(3, -115.f) == -115.f, "EndDeg -115");
    Check(sh::EndDeg(3, 165.f) != 0.f, "EndDeg deliberate miss (ON is not 0)");
}

// (3) Publishable: state 3 / 4, the action the game offers == ActionFor(state), CanExecute - only those two of 3 x 4 x 2
static void TestPublishableAllCombinations()
{
    const int states[3] = { 3, 4, 2 };
    const int actions[4] = { 14, 15, 22, 0 };
    int n = 0;
    for (int s : states)
        for (int a : actions)
            for (int ce = 0; ce < 2; ++ce) {
                const bool want = ce == 1 && ((s == 4 && a == 14) || (s == 3 && a == 15));
                const bool got = sh::Publishable(s, a, ce == 1);
                if (got) ++n;
                Check(got == want, "Publishable combination");
            }
    Check(n == 2, "Publishable exactly 2 true of 24");
    Check(!sh::Publishable(4, 14, false), "Publishable deliberate miss (CanExecute false must refuse)");
    Check(!sh::Publishable(4, 22, true), "Publishable: a DayTime panel out of hours (action 22) is not ours");
}

// (4) the null pick only when ready AND publishable
static void TestNullPickOnlyWhenReady()
{
    Check(sh::PickIsNulled(true, true), "PickIsNulled ready + publishable");
    Check(!sh::PickIsNulled(true, false), "PickIsNulled not publishable");
    Check(!sh::PickIsNulled(false, true), "PickIsNulled not ready (refused row / bone / write)");
    Check(!sh::PickIsNulled(false, false), "PickIsNulled neither");
}

// (5) ClampTravel into [min(0, onDeg), max(0, onDeg)]
static void TestClampTravel()
{
    Check(sh::ClampTravel(-10.f, 165.f) == 0.f, "ClampTravel -10 -> 0");
    Check(sh::ClampTravel(170.f, 165.f) == 165.f, "ClampTravel 170 -> 165");
    Check(sh::ClampTravel(80.f, 165.f) == 80.f, "ClampTravel 80 kept");
    Check(sh::ClampTravel(10.f, -115.f) == 0.f, "ClampTravel mirrored +10 -> 0");
    Check(sh::ClampTravel(-120.f, -115.f) == -115.f, "ClampTravel mirrored -120 -> -115");
    Check(sh::ClampTravel(-50.f, -115.f) == -50.f, "ClampTravel mirrored -50 kept");
}

static sh::Grab GrabAt(int state, float onDeg)
{
    sh::Grab g;
    g.side = 0;
    g.startState = state;
    g.startDeg = sh::EndDeg(state, onDeg);
    g.deg = g.startDeg;
    return g;
}

// (6) CrossesFlip at frac 0.5: from OFF on the way to ON; from ON on the way back; not backwards; both signs
static void TestCrossesFlip()
{
    const sh::Grab off = GrabAt(4, 165.f), on = GrabAt(3, 165.f);
    Check(sh::CrossesFlip(off, 82.4f, 82.6f, 165.f, 0.5f), "CrossesFlip OFF 82.4 -> 82.6");
    Check(!sh::CrossesFlip(off, 82.6f, 82.7f, 165.f, 0.5f), "CrossesFlip OFF already past");
    Check(!sh::CrossesFlip(off, 82.6f, 82.4f, 165.f, 0.5f), "CrossesFlip OFF going back");
    Check(sh::CrossesFlip(on, 82.6f, 82.4f, 165.f, 0.5f), "CrossesFlip ON 82.6 -> 82.4");
    Check(!sh::CrossesFlip(on, 82.4f, 82.6f, 165.f, 0.5f), "CrossesFlip ON the wrong way");
    const sh::Grab offN = GrabAt(4, -115.f), onN = GrabAt(3, -115.f);
    Check(sh::CrossesFlip(offN, -57.4f, -57.6f, -115.f, 0.5f), "CrossesFlip mirrored OFF");
    Check(sh::CrossesFlip(onN, -57.6f, -57.4f, -115.f, 0.5f), "CrossesFlip mirrored ON");
    // deliberate miss: a flip point at 0.4 would fire here - 0.5 must not
    Check(!sh::CrossesFlip(off, 65.0f, 67.0f, 165.f, 0.5f), "CrossesFlip deliberate miss (0.4 x 165 = 66 is not the 0.5 point)");
}

// (7) one flip per grab: after a CHANGED state the grab no longer follows; the caller tests Follows before CrossesFlip
static void TestOneFlipPerGrab()
{
    sh::Grab g = GrabAt(4, 165.f);
    Check(sh::Follows(g), "Follows before the flip");
    g.deg = 82.6f;
    g = sh::OnFlipResult(g, 3);
    Check(!sh::Follows(g), "OneFlipPerGrab - no follow after the flip");
    // a changed state: deg stays the flip angle (logged; the game's jump draws the end, ours stops) - NOT sent back to the start
    Check(g.deg == 82.6f, "OneFlipPerGrab - a changed flip keeps the flip angle (not sent back)");
    const bool again = sh::Follows(g) && sh::CrossesFlip(g, 82.6f, 82.4f, 165.f, 0.5f);
    Check(!again, "OneFlipPerGrab - rocking back across the point fires nothing");
}

// (8) the game refused (state unchanged): back to where the grab started, no retry in that grab
static void TestFlipRefusedBackToStart()
{
    sh::Grab g = GrabAt(4, 165.f);
    g.deg = 90.f;
    g = sh::OnFlipResult(g, 4);
    Check(g.deg == 0.f, "FlipRefused_BackToStart - deg == startDeg");
    Check(!sh::Follows(g), "FlipRefused_BackToStart - no retry in that grab");
    sh::Grab h = GrabAt(3, 165.f);
    h.deg = 70.f;
    h = sh::OnFlipResult(h, 3);
    Check(h.deg == 165.f, "FlipRefused_BackToStart from ON");
}

// (9) a second hand on a held switch is refused; a free one takes
static void TestSecondHandRefused()
{
    sh::Grab none;
    Check(sh::CanTake(none, 1), "CanTake a free switch");
    sh::Grab held = GrabAt(4, 165.f);
    held.side = 0;
    Check(!sh::CanTake(held, 1), "SecondHandRefused (left on the right's switch)");
    Check(!sh::CanTake(held, 0), "SecondHandRefused (same hand again)");
}

// (10) a partner / quest changes the state while held -> release; not after our own flip; not when unchanged
static void TestStateChangedReleases()
{
    sh::Grab g = GrabAt(4, 165.f);
    Check(sh::StateChangedElsewhere(g, 3), "StateChanged_Releases (4 -> 3 while held)");
    Check(!sh::StateChangedElsewhere(g, 4), "StateChanged_Releases unchanged");
    g = sh::OnFlipResult(g, 3);
    Check(!sh::StateChangedElsewhere(g, 3), "StateChanged_Releases not for our own flip");
    sh::Grab none;
    Check(!sh::StateChangedElsewhere(none, 3), "StateChanged_Releases nobody holds it");
}

// (11) MeshRow: GetMeshName's string (folder / case / extension vary) -> the table row; other switch meshes -> -1
static void TestMeshRow()
{
    Check(sh::MeshRow("data/meshes/anim_fuse_boxes_lever.msh") == 0, "MeshRow lever with folder + ext");
    Check(sh::MeshRow("CIRCUIT_BOX_PANEL_A") == 1, "MeshRow panel upper case");
    Check(sh::MeshRow("a\\b\\circuit_box_panel_a.msh") == 1, "MeshRow panel backslash folder");
    Check(sh::MeshRow("circuit_box_switch.msh") == -1, "MeshRow the press-only switch is not ours");
    Check(sh::MeshRow("circuit_box_fuse_panel_a") == -1, "MeshRow the fuse panel is not ours");
    Check(sh::MeshRow("") == -1 && sh::MeshRow(nullptr) == -1, "MeshRow empty / null");
    Check(sh::MeshRow("anim_fuse_boxes_lever_b") == -1, "MeshRow deliberate miss (a longer name is not a prefix match)");
}

// (12) the table through the runtime's maths: the angle read back from the written local is the angle written (each row, both ends
// and the flip point) - the table's axis and offLocal are in one frame (lidhand_logic.h LidLocal / LidAngleFromLocal)
static void TestTableRoundTrip()
{
    for (int r = 0; r < sh::kSwitchRows; ++r) {
        const sh::SwitchHinge& h = sh::kSwitchHinges[r];
        const float angles[3] = { 0.f, 0.5f * h.onDeg, h.onDeg };
        for (float a : angles) {
            float L[12];
            dlvr::lidhand::LidLocal(h.offLocal, h.axis, a, L);
            const double back = dlvr::lidhand::LidAngleFromLocal(h.offLocal, L, h.axis);
            Check(std::fabs(back - a) < 0.01, "TableRoundTrip angle back == angle written");
            Check(std::fabs(L[3] - h.pivot[0]) < 1e-5 && std::fabs(L[7] - h.pivot[1]) < 1e-5 && std::fabs(L[11] - h.pivot[2]) < 1e-5,
                  "TableRoundTrip pivot kept");
        }
        Check(std::fabs(h.onDeg - (r == 0 ? 165.0 : 115.0)) < 0.5, "Table onDeg = the Phase 1 value");
    }
}

// (13) the palm pin's freshness (trace 20261209_1530): a published handle point within kPinFreshMs is pinned; older, unset, or a clock
// that went backwards is not
static void TestPinFresh()
{
    Check(sh::PinFresh(1000, 1000), "PinFresh at 0 ms");
    Check(sh::PinFresh(1100, 1000), "PinFresh at 100 ms");
    Check(!sh::PinFresh(1101, 1000), "PinFresh stale at 101 ms");
    Check(!sh::PinFresh(1000, 0), "PinFresh never published");
    Check(!sh::PinFresh(900, 1000), "PinFresh clock behind the stamp");
    Check(sh::kPinFreshMs == 100, "PinFresh deliberate miss guard (the trace's 100 ms)");
}

// (14) the fist point (trace 20261209_1605, Jay's v2 placements): the lever's pin target is ON the knob line at each hand's spot; the
// safe-zone row keeps its table grip; the hand offsets are Jay's read-backs; a bad row / side gives false
static void TestPinTargetAndFist()
{
    float t[3];
    Check(sh::PinTarget(0, 0, t) && std::fabs(t[0] - 0.206675) < 1e-6 && t[1] == 0.f && t[2] == 0.f, "PinTarget lever RIGHT on the knob line");
    Check(sh::PinTarget(0, 1, t) && std::fabs(t[0] - 0.170219) < 1e-6 && t[1] == 0.f && t[2] == 0.f, "PinTarget lever LEFT on the knob line");
    const float* g = sh::kSwitchHinges[1].grip;
    Check(sh::PinTarget(1, 0, t) && t[0] == g[0] && t[1] == g[1] && t[2] == g[2], "PinTarget safe-zone = its table grip (right)");
    Check(sh::PinTarget(1, 1, t) && t[0] == g[0] && t[1] == g[1] && t[2] == g[2], "PinTarget safe-zone = its table grip (left)");
    Check(!sh::PinTarget(2, 0, t) && !sh::PinTarget(-1, 0, t) && !sh::PinTarget(0, 2, t), "PinTarget refuses a bad row / side");
    const double r = std::sqrt(double(sh::kFistOffset[0][0]) * sh::kFistOffset[0][0] + double(sh::kFistOffset[0][1]) * sh::kFistOffset[0][1] +
                               double(sh::kFistOffset[0][2]) * sh::kFistOffset[0][2]);
    const double l = std::sqrt(double(sh::kFistOffset[1][0]) * sh::kFistOffset[1][0] + double(sh::kFistOffset[1][1]) * sh::kFistOffset[1][1] +
                               double(sh::kFistOffset[1][2]) * sh::kFistOffset[1][2]);
    Check(std::fabs(r - 0.01054) < 0.0001 && std::fabs(l - 0.01033) < 0.0001, "kFistOffset = Jay's read-backs (10.54 / 10.33 mm)");
    Check(sh::kFistOffset[0][0] < 0.f && sh::kFistOffset[1][0] < 0.f, "kFistOffset back toward the wrist on both hands (deliberate-miss guard)");
}

// (15) the lever HOLD (trace 20261209_1625): the lever row has a posed hand per side (the generated table), orthonormal; the safe-zone
// row has none (keeps the fist pin); a bad row / side refuses
static void TestHoldFor()
{
    float h[12];
    for (int s = 0; s < 2; ++s) {
        Check(sh::HoldFor(0, s, sh::kStateOff, h), "HoldFor lever has a hold");
        bool same = true;
        for (int k = 0; k < 12; ++k) { same = same && h[k] == sh::kLeverHold[s][k]; }
        Check(same, "HoldFor from OFF returns the pull-down row");
        // trace 20261209_1700: a grab that starts at ON (the handle down) takes the PUSH-UP grip
        float u[12];
        Check(sh::HoldFor(0, s, sh::kStateOn, u), "HoldFor lever from ON has a hold");
        bool sameUp = true, differs = false;
        for (int k = 0; k < 12; ++k) { sameUp = sameUp && u[k] == sh::kLeverHoldUp[s][k]; differs = differs || u[k] != h[k]; }
        Check(sameUp, "HoldFor from ON returns the push-up row");
        Check(differs, "HoldFor push-up != pull-down (deliberate-miss guard: the same grip both ways is the SW5 bug)");
        double worst = 0.0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                double d = 0.0;
                for (int k = 0; k < 3; ++k) { d += double(h[3 + 3 * i + k]) * h[3 + 3 * j + k]; }
                worst = std::fmax(worst, std::fabs(d - (i == j ? 1.0 : 0.0)));
            }
        Check(worst < 1e-5, "HoldFor rotation orthonormal");
    }
    Check(!sh::HoldFor(1, 0, sh::kStateOff, h) && !sh::HoldFor(1, 1, sh::kStateOn, h), "HoldFor: the safe-zone bar has no posed hold");
    Check(!sh::HoldFor(0, 2, sh::kStateOff, h) && !sh::HoldFor(2, 0, sh::kStateOff, h) && !sh::HoldFor(-1, 0, sh::kStateOff, h),
          "HoldFor refuses a bad row / side");
}

// ---- THE TRAP BOX (plan docs/superpowers/plans/2026-12-09-trap-box-by-hand.md Task 3; trace 20261209_2100_trap_box.md) ----

// (T1) TrapPublishable: only the game offering Use (3), its CanExecute true AND the linked trap read -> ours. 2 x 2 x 2 + action 14.
static void TestTrapPublishableNeedsTrap()
{
    int on = 0;
    for (int a = 0; a < 2; ++a)
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < 2; ++t) {
                const bool r = sh::TrapPublishable(a ? 3 : 0, c != 0, t != 0);
                on += r ? 1 : 0;
                Check(r == (a && c && t), "TrapPublishable truth table");
            }
    Check(on == 1, "TrapPublishable: exactly one of 8 true");
    Check(!sh::TrapPublishable(14, true, true) && !sh::TrapPublishable(22, true, true), "TrapPublishable: a switch action is not Use");
    Check(!sh::TrapPublishable(3, true, false), "TrapPublishable deliberate miss (no trap read -> never ours)");
}

// (T2) SwitchReachable: the hatch open at least the CLEAR angle, on the side its travel goes (both signs)
static void TestSwitchReachable()
{
    const double clear = sh::kTrapClearDeg, on = sh::kTrapHatch.onDeg;
    Check(!sh::SwitchReachable(float(clear - 0.1), float(clear), float(on)), "SwitchReachable just below CLEAR = false");
    Check(sh::SwitchReachable(float(clear), float(clear), float(on)), "SwitchReachable at CLEAR = true");
    Check(sh::SwitchReachable(float(on), float(clear), float(on)), "SwitchReachable fully open = true");
    Check(!sh::SwitchReachable(0.0f, float(clear), float(on)), "SwitchReachable shut = false");
    Check(!sh::SwitchReachable(-50.0f, -69.0f, -177.8f) && sh::SwitchReachable(-69.0f, -69.0f, -177.8f) &&
          sh::SwitchReachable(-120.0f, -69.0f, -177.8f), "SwitchReachable mirrored for a negative travel");
}

// (T3) PickPart: the switch whenever it may be taken and is in reach; else the hatch in reach; else nothing
static void TestPickPart()
{
    Check(sh::PickPart(0.10f, 0.12f, true) == sh::Part::Switch, "PickPart_SwitchWhenReachable (hatch 0.10, switch 0.12)");
    Check(sh::PickPart(0.10f, 0.05f, false) == sh::Part::Hatch, "PickPart_HatchWhenNot (switch nearer but not reachable)");
    Check(sh::PickPart(0.25f, 0.30f, true) == sh::Part::None, "PickPart_None (both beyond 0.20 m)");
    Check(sh::PickPart(0.25f, 0.15f, true) == sh::Part::Switch && sh::PickPart(0.15f, 0.25f, true) == sh::Part::Hatch,
          "PickPart: only one in reach");
    Check(sh::PickPart(0.10f, 0.05f, false) != sh::Part::Switch, "PickPart deliberate miss (switchOk ignored)");
}

// (T4) HatchFollows: the hatch moves with its hand only while no hand holds the switch (locked under a held switch)
static void TestHatchFollowsLockedBySwitch()
{
    sh::Grab h, s;
    Check(!sh::HatchFollows(h, s), "HatchFollows: nobody holds the hatch");
    h.side = 1;
    Check(sh::HatchFollows(h, s), "HatchFollows: held, switch free");
    s.side = 0;
    Check(!sh::HatchFollows(h, s), "HatchFollows_LockedBySwitch");
}

// (T5) the switch flip: CrossesFlip from 0 at frac 0.5 of the table's 90 deg; the result read on the trap's armed byte
static void TestTrapFlip()
{
    const double on = sh::kTrapSwitch.onDeg;
    sh::Grab g;
    g.side = 0;
    Check(sh::CrossesFlip(g, 44.9f, 45.1f, float(on), 0.5f), "TrapFlip_AtHalf 44.9 -> 45.1");
    Check(!sh::CrossesFlip(g, 45.1f, 44.9f, float(on), 0.5f), "TrapFlip: back down does not flip");
    Check(!sh::CrossesFlip(g, 44.9f, 45.1f, float(on), 0.4f), "TrapFlip deliberate miss (a 0.4 flip point is not crossed at 45)");
    Check(sh::TrapArmedByUs(0, 1) && !sh::TrapArmedByUs(1, 1) && !sh::TrapArmedByUs(0, 0) && !sh::TrapArmedByUs(-1, 1),
          "TrapArmedByUs only 0 -> 1");
    g.deg = 45.1f;
    const sh::Grab r = sh::OnTrapFlipResult(g, false, float(on));
    Check(r.flipped && r.deg == 0.0f, "TrapFlipRefused_BackToZero");
    const sh::Grab a = sh::OnTrapFlipResult(g, true, float(on));
    Check(a.flipped && a.deg == float(on), "TrapArmed_StaysAt90");
    Check(!sh::Follows(a) && !sh::Follows(r), "one flip per grab (trap)");
}

// (T6) a partner / the game arms the trap while our hand holds the switch, before our flip -> release
static void TestTrapArmedElsewhereReleases()
{
    sh::Grab g;
    Check(!sh::TrapArmedElsewhere(g, 1), "TrapArmedElsewhere: nobody holds it");
    g.side = 1;
    Check(sh::TrapArmedElsewhere(g, 1), "TrapArmedElsewhere_Releases");
    Check(!sh::TrapArmedElsewhere(g, 0), "TrapArmedElsewhere: still unarmed");
    g.flipped = true;
    Check(!sh::TrapArmedElsewhere(g, 1), "TrapArmedElsewhere: our own flip armed it");
}

// (T7) BreakerDeg: linear with the switch's turn, clamped to the breaker's travel
static void TestBreakerDeg()
{
    const double on = sh::kTrapSwitch.onDeg, end = sh::kTrapBreakers[0].endDeg;
    Check(sh::BreakerDeg(0.0f, float(on), float(end)) == 0.0f, "BreakerDeg 0 -> 0");
    Check(std::fabs(double(sh::BreakerDeg(float(on / 2), float(on), float(end))) - end / 2) < 1e-3, "BreakerDeg half -> half");
    Check(std::fabs(double(sh::BreakerDeg(float(on), float(on), float(end))) - end) < 1e-3, "BreakerDeg end -> end");
    Check(std::fabs(double(sh::BreakerDeg(120.0f, float(on), float(end))) - end) < 1e-3, "BreakerDeg past the end -> end");
    Check(sh::BreakerDeg(-10.0f, float(on), float(end)) == 0.0f, "BreakerDeg below 0 -> 0");
}

// (T8) the generated trap rows as Task 2 measured them (a stale / wrong table fails here, not in the headset)
static void TestTrapTable()
{
    Check(std::fabs(double(sh::kTrapHatch.onDeg) - 177.8437) < 1e-3 && std::strcmp(sh::kTrapHatch.bone, "bone_hatch") == 0,
          "kTrapHatch row");
    Check(std::fabs(double(sh::kTrapSwitch.onDeg) - 90.0038) < 1e-3 && std::strcmp(sh::kTrapSwitch.bone, "bone_switch") == 0,
          "kTrapSwitch row");
    Check(sh::kTrapBreakerN == 4, "kTrapBreakerN 4");
    for (int i = 0; i < sh::kTrapBreakerN; ++i) {
        Check(std::fabs(double(sh::kTrapBreakers[i].endDeg) - 74.9969) < 1e-3, "kTrapBreakers endDeg 75");
    }
    Check(sh::kTrapClearDeg == 69.0f && !sh::kTrapSwitchByTwist, "CLEAR 69, switch by position");
    Check(std::strcmp(sh::kTrapHatch.mesh, "electric_switch_box_a") == 0 && sh::MeshRow("electric_switch_box_a") < 0,
          "the trap mesh is not a lever / panel row (MeshRow refuses it)");
}

// (T9) IsTrapMesh: GetMeshName's string (folder, case, ".msh" vary) -> exactly electric_switch_box_a; the car alarm / bbox / a lever not
static void TestIsTrapMesh()
{
    Check(sh::IsTrapMesh("electric_switch_box_a") && sh::IsTrapMesh("data/meshes/Electric_Switch_Box_A.msh") &&
          sh::IsTrapMesh("x\\y\\electric_switch_box_a.MSH"), "IsTrapMesh: name / folder / case / extension");
    Check(!sh::IsTrapMesh("ve_sedan_c_bonnet.msh") && !sh::IsTrapMesh("bbox.msh") && !sh::IsTrapMesh("anim_fuse_boxes_lever"),
          "IsTrapMesh: car alarm / bbox / lever refused");
    Check(!sh::IsTrapMesh("electric_switch_box_ab") && !sh::IsTrapMesh("electric_switch_box") && !sh::IsTrapMesh("") &&
          !sh::IsTrapMesh(nullptr), "IsTrapMesh deliberate misses (prefix / suffix / empty / null)");
}

// (T10) REVIEW C1 - the hand's angle about a hinge comes from atan2 (+-180): a hatch travelling 177.84 deg reaches the wrap ~2 deg
// past either end. UnwrapNear keeps the running (unclamped) angle continuous across the wrap.
static void TestUnwrapNear()
{
    const double on = sh::kTrapHatch.onDeg;
    // grabbed shut (start 0), swung open past the stop: the hand's delta 181.1 arrives as -178.9 (raw -178.9)
    const float r1 = sh::UnwrapNear(-178.9f, 179.5f);
    Check(std::fabs(double(r1) - 181.1) < 1e-3, "UnwrapNear: +181.1 past the wrap stays +181.1");
    Check(sh::ClampTravel(r1, float(on)) == float(on), "C1 open past the stop -> held at OPEN, not snapped shut");
    Check(sh::ClampTravel(-178.9f, float(on)) == 0.0f, "C1 deliberate miss (without the unwrap it snaps SHUT)");
    // grabbed open (start 177.84), pushed shut past the stop: delta -180.5 arrives as +179.5 -> raw 357.34, previous raw -1.0
    const float r2 = sh::UnwrapNear(float(on) + 179.5f, -1.0f);
    Check(std::fabs(double(r2) - (on + 179.5 - 360.0)) < 1e-3, "UnwrapNear: shut past the stop stays below 0");
    Check(sh::ClampTravel(r2, float(on)) == 0.0f, "C1 shut past the stop -> held SHUT, not flown open");
    // far past the stop, the running angle keeps counting (the hand all the way round)
    Check(std::fabs(double(sh::UnwrapNear(-160.0f, 190.0f)) - 200.0) < 1e-3, "UnwrapNear: 200 deg stays 200");
    // no wrap: unchanged
    Check(sh::UnwrapNear(45.0f, 40.0f) == 45.0f && sh::UnwrapNear(-10.0f, 5.0f) == -10.0f, "UnwrapNear: a small step is unchanged");
}

// (T11) REVIEW I1 - the switch turned by the hand's travel applied at its grip as anchored at the grab: a grab on the hub (the axis line)
// still gives a steady angle with the arm's own radius
static void TestAnchoredHand()
{
    // the switch about the world Z axis through the origin; its grip 0.108 m out on +X; the hand grabbed ON the axis
    const float piv[3] = { 0.0f, 0.0f, 0.0f }, ax[3] = { 0.0f, 0.0f, 1.0f }, grip[3] = { 0.108f, 0.0f, 0.0f };
    const float grab[3] = { 0.0f, 0.0f, 0.0f }, hand[3] = { 0.0f, 0.02f, 0.0f };   // the hand moved 2 cm sideways
    float b[3];
    sh::AnchoredHand(grip, grab, hand, b);
    Check(b[0] == 0.108f && b[1] == 0.02f && b[2] == 0.0f, "AnchoredHand = grip + (hand - grab)");
    const double a = dlvr::lidhand::HandAngleDeg(piv, ax, grip, b);
    Check(std::fabs(a - std::atan2(0.02, 0.108) * 180.0 / 3.14159265358979) < 1e-3, "I1 anchored: 2 cm at the grip = 10.5 deg");
    const double raw = dlvr::lidhand::HandAngleDeg(piv, ax, grab, hand);
    Check(raw == 0.0, "I1 deliberate miss (unanchored, a grab on the axis measures nothing / jumps)");
}

int main()
{
    TestUnwrapNear();
    TestAnchoredHand();
    TestIsTrapMesh();
    TestTrapPublishableNeedsTrap();
    TestSwitchReachable();
    TestPickPart();
    TestHatchFollowsLockedBySwitch();
    TestTrapFlip();
    TestTrapArmedElsewhereReleases();
    TestBreakerDeg();
    TestTrapTable();
    TestPinFresh();
    TestPinTargetAndFist();
    TestHoldFor();
    TestActionFor();
    TestEndDeg();
    TestPublishableAllCombinations();
    TestNullPickOnlyWhenReady();
    TestClampTravel();
    TestCrossesFlip();
    TestOneFlipPerGrab();
    TestFlipRefusedBackToStart();
    TestSecondHandRefused();
    TestStateChangedReleases();
    TestMeshRow();
    TestTableRoundTrip();
    std::printf("switchhand_logic_test: %d failure(s)\n", g_fail);
    return g_fail;
}
