// Standalone unit test for src_beta/src/ovr2xr/trigswap_logic.h - NOT part of the DLL build (plan 2026-12-11-f5b-stage1-left-wield-guns
// Task 3, trace docs/traces/20261211_1820_f5b_pure_mirror_trigswap.md). The trigger mapping changes only while BOTH triggers are
// released, so a trigger held through the edge never changes meaning (a held grapple trigger never becomes a shot). Exit = failures.
#include "trigswap_logic.h"

#include <cstdio>

using namespace dlvr::trigswap;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

constexpr float kRel = 0.05f;

// The scenario, with the release threshold as a parameter (the CONTROL runs it at 1.0). Returns the failed expectations.
static int Scenario(float released, bool verbose)
{
    int fails = 0;
    auto expect = [&](bool c, const char* what) {
        if (!c) {
            ++fails;
            if (verbose) { std::printf("  (released %.2f) %s\n", released, what); }
        }
    };
    {   // swap on, both released -> on at once
        Latch s;
        expect(Step(s, true, 0.0f, 0.0f, released), "swap on, both released");
    }
    {   // swap on while the LEFT trigger is held 0.8: stays off until both <= 0.05
        Latch s;
        expect(!Step(s, true, 0.8f, 0.0f, released), "swap on, left held 0.8 -> still off");
        expect(!Step(s, true, 0.3f, 0.0f, released), "left easing 0.3 -> still off");
        expect(Step(s, true, 0.05f, 0.0f, released), "left at the threshold -> on");
    }
    {   // swap off on wield end while the RIGHT trigger is held: stays on until released
        Latch s;
        Step(s, true, 0.0f, 0.0f, released);
        expect(Step(s, false, 0.0f, 0.9f, released), "swap off, right held 0.9 -> still on");
        expect(!Step(s, false, 0.0f, 0.0f, released), "both released -> off");
    }
    {   // no change when want == swapped, whatever the triggers
        Latch s;
        expect(!Step(s, false, 1.0f, 1.0f, released), "off and wanted off, both held -> off");
        Step(s, true, 0.0f, 0.0f, released);
        expect(Step(s, true, 1.0f, 1.0f, released), "on and wanted on, both held -> on");
    }
    return fails;
}

int main()
{
    CHECK(Scenario(kRel, true) == 0);
    // CONTROL: with released = 1.0 every trigger value counts as released, so the held cases swap at once - exactly the 3 held-edge
    // expectations (left 0.8, left 0.3, right 0.9) must fail. Proves the scenario can see a swap across a held trigger.
    const int c = Scenario(1.0f, false);
    std::printf("trigswap: CONTROL (released 1.0) failed %d expectation(s), want 3\n", c);
    CHECK(c == 3);
    std::printf("trigswap_logic_test: %d failure(s)\n", g_fail);
    return g_fail;
}
