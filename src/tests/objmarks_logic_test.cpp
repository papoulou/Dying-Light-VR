// objmarks_logic_test.cpp - standalone tests for objmarks_logic.h (plan docs/superpowers/plans/2026-12-10-quest-objective-markers-at-
// depth.md Task 1; trace docs/traces/20261210_1600_objective_markers_at_depth.md). Compile with cl (memory unit-tests-compile-with-cl):
//   cl /nologo /EHsc /W4 /std:c++17 /I "<tree>\src\ovr2xr" "<tree>\src\tests\objmarks_logic_test.cpp" /Fe:objmarks_logic_test.exe
// Prints "objmarks_logic: N failure(s)" and exits N.
#include "objmarks_logic.h"

#include <cmath>
#include <cstdio>

namespace {

int g_fail = 0;

void Check(bool ok, const char* what)
{
    if (!ok) {
        ++g_fail;
        std::printf("FAIL: %s\n", what);
    }
}

bool Near(double a, double b) { return std::fabs(a - b) < 1e-4; }

}  // namespace

int main()
{
    using namespace dlvr::objmarks;

    // HoldTimer(gameTimer, now, holdUntil, always) -> the value to write, or NAN for "no write"
    Check(Near(HoldTimer(0.0f, 100.0, 111.0, false), 11.0), "HoldTimer: new objective, timer 0 -> write 11");
    Check(std::isnan(HoldTimer(10.98f, 100.0, 111.0, false)), "HoldTimer: already within 0.05 of the hold -> no write");
    Check(Near(HoldTimer(5.0f, 100.0, 111.0, false), 11.0), "HoldTimer: timer below the hold -> write 11");
    Check(std::isnan(HoldTimer(11.0f, 100.0, 105.0, false)), "HoldTimer: never lowers the game's own (Survivor Sense) timer");
    Check(Near(HoldTimer(0.0f, 100.0, 0.0, true), 1.0), "HoldTimer: switch on, timer 0 -> write 1");
    Check(Near(HoldTimer(0.5f, 100.0, 0.0, true), 1.0), "HoldTimer: switch on, timer 0.5 -> write 1");
    Check(std::isnan(HoldTimer(2.0f, 100.0, 0.0, true)), "HoldTimer: switch on, timer above 1 -> no write");
    Check(std::isnan(HoldTimer(0.0f, 100.0, 0.0, false)), "HoldTimer: nothing to hold -> no write");
    Check(std::isnan(HoldTimer(NAN, 100.0, 111.0, false)), "HoldTimer: game timer NaN -> no write");
    Check(std::isnan(HoldTimer(0.0f, NAN, 111.0, false)), "HoldTimer: now NaN -> no write");
    Check(std::isnan(HoldTimer(0.0f, 112.0, 111.0, false)), "HoldTimer: the hold has expired -> no write");

    // SeenSet: first registration of a location since its level appeared
    {
        int a = 0, b = 0;
        int L1 = 0, L2 = 0;
        SeenSet s;
        Check(s.FirstTime(&a, &L1), "SeenSet: a on L1 first time -> true");
        Check(!s.FirstTime(&a, &L1), "SeenSet: a on L1 again -> false");
        Check(s.FirstTime(&b, &L1), "SeenSet: b on L1 -> true");
        Check(s.Size() == 2, "SeenSet: size 2");
        Check(s.FirstTime(&a, &L2), "SeenSet: a on L2 (level changed, set cleared) -> true");
        Check(s.FirstTime(&b, &L2), "SeenSet: b on L2 -> true");
        Check(s.Size() == 2, "SeenSet: size 2 after the level change");
        Check(!s.FirstTime(nullptr, &L2), "SeenSet: null location -> false");
        s.Clear();
        Check(s.Size() == 0, "SeenSet: Clear empties");
    }
    {
        static int locs[300];
        int L = 0;
        SeenSet s;
        bool all = true;
        for (int i = 0; i < 256; ++i) { all = all && s.FirstTime(&locs[i], &L); }
        Check(all, "SeenSet: 256 distinct locations all first-time");
        Check(!s.FirstTime(&locs[256], &L), "SeenSet: the 257th -> false (full, no trigger)");
        Check(s.Overflow() == 1, "SeenSet: the overflow is counted");
    }

    // ShowDecision(havePoint, haveIcon, recordAgeS, compVisible, index, facingOk)
    Check(ShowDecision(true, true, 0.0, true, 0, true) == Why::Show, "ShowDecision: all good -> Show");
    Check(ShowDecision(true, true, 0.3, true, 0, true) == Why::Stale, "ShowDecision: age 0.3 -> Stale");
    Check(ShowDecision(true, true, -1.0, true, 0, true) == Why::Stale, "ShowDecision: negative age -> Stale");
    Check(ShowDecision(true, true, NAN, true, 0, true) == Why::Stale, "ShowDecision: NaN age -> Stale");
    Check(ShowDecision(true, true, 0.1, false, 0, true) == Why::CompHidden, "ShowDecision: component hidden -> CompHidden");
    Check(ShowDecision(false, true, 0.1, true, 0, true) == Why::NoPoint, "ShowDecision: no point -> NoPoint");
    Check(ShowDecision(true, false, 0.1, true, 0, true) == Why::NoIcon, "ShowDecision: no icon -> NoIcon");
    Check(ShowDecision(true, true, 0.1, true, 8, true) == Why::OverMax, "ShowDecision: index 8 -> OverMax");
    Check(ShowDecision(true, true, 0.1, true, 7, true) == Why::Show, "ShowDecision: index 7 -> Show");
    Check(ShowDecision(true, true, 0.1, true, 0, false) == Why::Degenerate, "ShowDecision: facing failed -> Degenerate");
    Check(ShowDecision(true, false, 0.3, true, 0, true) == Why::Stale, "ShowDecision: stale AND no icon -> Stale (order)");
    Check(ShowDecision(false, false, 0.1, false, 9, false) == Why::CompHidden, "ShowDecision: component hidden first (order)");
    Check(ShowDecision(false, false, 0.1, true, 0, true) == Why::NoPoint, "ShowDecision: no point AND no icon -> NoPoint (order)");
    Check(ShowDecision(true, false, 0.1, true, 9, false) == Why::NoIcon, "ShowDecision: no icon before over-max / facing (order)");

    // NewObjHold (trace 20261210_1600_objmarks_newobj_hold; RUN OM1 15:28:03): the 11 s count only while a marker of ours is SHOWN
    {
        NewObjHold h;
        Check(Near(h.Step(0.007, false), 0.0), "NewObjHold: nothing arrived -> no hold");
        h.Arrive();
        Check(Near(h.Step(0.0, false), 11.0), "NewObjHold: arrival -> hold 11");
        double v = 0.0;
        for (int i = 0; i < 2000; ++i) { v = h.Step(0.01, false); }   // 20 s with the HUD hidden: nothing shown
        Check(Near(v, 11.0), "NewObjHold: 20 s never shown -> still 11 pending (the dialogue case)");
        for (int i = 0; i < 500; ++i) { v = h.Step(0.01, true); }     // 5 s shown
        Check(std::fabs(v - 6.0) < 0.02, "NewObjHold: 5 s shown -> 6 left");
        for (int i = 0; i < 300; ++i) { v = h.Step(0.01, false); }    // hidden again 3 s: paused
        Check(std::fabs(v - 6.0) < 0.02, "NewObjHold: hidden again -> paused at 6");
        for (int i = 0; i < 700; ++i) { v = h.Step(0.01, true); }     // 7 s shown: runs out
        Check(Near(v, 0.0), "NewObjHold: 11 s shown in total -> hold ends (0)");
        Check(h.Ended() == 1 && h.GaveUp() == 0, "NewObjHold: one hold ended by showing, none given up");
        Check(Near(h.Step(0.01, true), 0.0), "NewObjHold: after the end -> stays 0");
    }
    {
        NewObjHold h;
        h.Arrive();
        double v = 11.0;
        for (int i = 0; i < 11990; ++i) { v = h.Step(0.01, false); }  // 119.9 s never shown
        Check(Near(v, 11.0), "NewObjHold: 119.9 s never shown -> still held");
        for (int i = 0; i < 20; ++i) { v = h.Step(0.01, false); }     // past 120 s
        Check(Near(v, 0.0), "NewObjHold: 120 s after the arrival -> given up (0)");
        Check(h.GaveUp() == 1 && h.Ended() == 0, "NewObjHold: counted as given up");
        Check(h.FirstShownAge() < 0.0, "NewObjHold: never shown -> first-shown age < 0");
    }
    {
        NewObjHold h;
        h.Arrive();
        double v = h.Step(30.0, true);   // a 30 s stall reported as one shown step: only 0.1 s counts
        Check(std::fabs(v - 10.9) < 1e-6, "NewObjHold: a long step counts at most 0.1 s of shown time");
        Check(std::fabs(h.FirstShownAge() - 30.0) < 1e-6, "NewObjHold: first shown 30 s after the arrival");
        v = h.Step(NAN, true);
        Check(std::fabs(v - 10.9) < 1e-6, "NewObjHold: NaN step -> no change");
        v = h.Step(-1.0, true);
        Check(std::fabs(v - 10.9) < 1e-6, "NewObjHold: negative step -> no change");
        h.Arrive();
        Check(Near(h.Step(0.0, false), 11.0), "NewObjHold: a second arrival re-arms 11");
        Check(h.FirstShownAge() < 0.0, "NewObjHold: re-arm clears first-shown age");
    }

    // IsChaseIcon (trace 20261210_1850): exactly the five chase-trap and three safehouse base icons of OUR locationsconfig.scr
    {
        const char* const chase[] = { "map_breaker_activated", "map_breaker_deactivated", "map_breaker_enabled", "map_breaker_disabled",
                                      "map_breaker_ready", "map_safe_zone", "map_safe_zone_inactive", "map_safe_zone_unpowered" };
        for (const char* n : chase) { Check(IsChaseIcon(n), n); }
        Check(!IsChaseIcon(nullptr), "IsChaseIcon: null -> false");
        Check(!IsChaseIcon(""), "IsChaseIcon: empty -> false");
        Check(!IsChaseIcon("map_objective_location"), "IsChaseIcon: a quest icon -> false");
        Check(!IsChaseIcon("map_safe_zone_x"), "IsChaseIcon: a longer name -> false (exact compare)");
        Check(!IsChaseIcon("map_breaker"), "IsChaseIcon: a prefix -> false (exact compare)");
        Check(!IsChaseIcon("MAP_SAFE_ZONE"), "IsChaseIcon: case differs -> false");
    }

    std::printf("objmarks_logic: %d failure(s)\n", g_fail);
    return g_fail;
}
