// Standalone unit test for src/ovr2xr/submitdrawn_retry.h - NOT part of the DLL build (trace docs/traces/20261211_1745_sd_fault_reenter.md).
// Exit code = number of failures.
#include "submitdrawn_retry.h"

#include <cstdio>

using namespace dlvr::sdretry;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

// Replays the submit block's switch logic: sdMode on/off per submit, a fault injected at given submits while the mode is on.
// Returns the number of submits spent ON in [1, last]; *switchOns counts switch-ons (the first included).
static int Replay(State& s, long long last, const long long* faultAt, int nFault, int* switchOns, bool ticked = true)
{
    bool on = false;
    int onCount = 0;
    *switchOns = 0;
    for (long long sub = 1; sub <= last; ++sub) {
        if (on) {
            bool fault = false;
            for (int i = 0; i < nFault; ++i) { if (faultAt[i] == sub) { fault = true; } }
            if (fault) { OnFault(s, sub); on = false; continue; }   // the fault submit releases everything: not "on"
            ++onCount;
        } else {
            if (!ticked) { Reset(s); }
            if (ticked && MayStart(s, sub)) { on = true; ++*switchOns; }
        }
    }
    return onCount;
}

int main()
{
    // 1. Never faulted: starts at once, Latched false, SinceFault -1.
    {
        State s;
        CHECK(MayStart(s, 1));
        CHECK(!Latched(s));
        CHECK(SinceFault(s, 50) == -1);
    }
    // 2. One fault (the logged one: submit 183): off for exactly kCooldownSubmits, then back on.
    {
        State s;
        OnFault(s, 183);
        CHECK(s.faults == 1);
        CHECK(!MayStart(s, 184));
        CHECK(!MayStart(s, 183 + kCooldownSubmits - 1));
        CHECK(MayStart(s, 183 + kCooldownSubmits));
        CHECK(SinceFault(s, 183 + kCooldownSubmits) == kCooldownSubmits);
    }
    // 3. The cap: kMaxFaults - 1 faults still retry, the kMaxFaults-th stays off for good (the old behaviour).
    {
        State s;
        for (int i = 1; i < kMaxFaults; ++i) { OnFault(s, i * 1000); }
        CHECK(!Latched(s));
        CHECK(MayStart(s, (kMaxFaults - 1) * 1000 + kCooldownSubmits));
        OnFault(s, kMaxFaults * 1000);
        CHECK(Latched(s));
        CHECK(!MayStart(s, kMaxFaults * 1000 + kCooldownSubmits));
        CHECK(!MayStart(s, 100000000));
    }
    // 4. Reset (the untick) clears a latch: starts at once again.
    {
        State s;
        for (int i = 0; i < kMaxFaults; ++i) { OnFault(s, i); }
        CHECK(Latched(s));
        Reset(s);
        CHECK(!Latched(s) && s.faults == 0 && MayStart(s, 7));
    }
    // 5. Replay that user's session: 1 fault at 183 of ~27,000 submits (5 min at 90 Hz). Before: on 182 submits. Now: off only for the
    //    fault submit + the cooldown.
    {
        State s;
        const long long f[] = { 183 };
        int ons = 0;
        const long long last = 27000;
        const int on = Replay(s, last, f, 1, &ons);
        CHECK(ons == 2);
        // off: the first switch-on submit, the fault submit (183), kCooldownSubmits - 1 waiting submits, the re-entry switch-on submit
        CHECK(on == static_cast<int>(last - (kCooldownSubmits + 2)));
        std::printf("replay 1 fault: on %d of %lld submits, switch-ons %d\n", on, last, ons);
    }
    // 6. A runtime that refuses at once every time: kMaxFaults faults then off for good; bounded switch-ons.
    {
        State s;
        long long f[64];
        int n = 0;
        // fault on the first ON submit after every switch-on: switch-on at 1 -> fault at 2; next switch-on at 2 + 90 -> fault +1 ...
        long long sub = 2;
        for (int i = 0; i < kMaxFaults + 3 && n < 64; ++i) { f[n++] = sub; sub += kCooldownSubmits + 1; }
        int ons = 0;
        Replay(s, 100000, f, n, &ons);
        CHECK(ons == kMaxFaults);
        CHECK(Latched(s));
        std::printf("replay refuse-always: switch-ons %d, faults %d (cap %d)\n", ons, s.faults, kMaxFaults);
    }
    // 7. CONTROL (the replay can fail): with the cooldown ignored a refuse-always runtime would switch on more than kMaxFaults times.
    {
        int ons = 0;
        bool on = false;
        int faults = 0;
        for (long long sub = 1; sub <= 1000; ++sub) {
            if (on) { ++faults; on = false; continue; }
            if (faults < 1000) { on = true; ++ons; }   // no cap, no cooldown
        }
        CHECK(ons > kMaxFaults);   // the control must differ from case 6
    }
    std::printf("submitdrawn_retry_test: %d failure(s)\n", g_fail);
    return g_fail;
}
