// Standalone unit test for src_beta/src/ovr2xr/weaponcatch_logic.h - NOT part of the DLL build.
// docs/superpowers/plans/2026-12-11-weapon-throw-catch.md Task 6. Exit code = number of failures.
#include "weaponcatch_logic.h"

#include <cstdio>

using namespace dlvr::wcatch;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

constexpr double kDt = 4.0;       // a ~250 Hz pad poll, ms
constexpr float  kReach = 0.25f;  // LootReachM's default (looting.cpp:77)

static Params P() { return { kReach, kMaxTrackMs }; }

// Left hand at x = -0.5, right hand at x = +0.5. Item on the x axis at `x`; each hand's distance = |x - hand x| (the caller's measure).
// Grips open, solo, flying.
static float Dist(float itemX, float handX) { return itemX > handX ? itemX - handX : handX - itemX; }
static Input At(Input i, float itemX, float leftX, float rightX)
{
    i.hand[0].dist = Dist(itemX, leftX);
    i.hand[1].dist = Dist(itemX, rightX);
    return i;
}
static Input In(double t, float itemX)
{
    Input i{};
    i.tMs = t;
    i.tracked = true;
    i.flyingOk = true;
    i.flying = true;
    i.solo = true;
    i.throwMs = 0.0;
    for (int h = 0; h < 2; ++h) {
        i.hand[h].gripOk = true;
        i.hand[h].grip = 0.0f;
        i.hand[h].distOk = true;
    }
    return At(i, itemX, -0.5f, 0.5f);
}

static Input Grip(Input i, int h, float g) { i.hand[h].grip = g; return i; }

static bool IsCatch(const Step& s, int side) { return s.ev == Ev::Catch && s.side == side; }

static void Catch_LeftEdgeInReach()
{
    Tracker t;
    CHECK(t.Update(In(0, 0.5f), P()).ev == Ev::Tracked);
    CHECK(t.Update(In(kDt, -0.4f), P()).ev == Ev::None);              // in the left reach, grip open
    const Step s = t.Update(Grip(In(2 * kDt, -0.4f), 0, 1.0f), P());  // left press edge
    CHECK(IsCatch(s, 0));
    CHECK(s.dist > 0.09f && s.dist < 0.11f);
}

static void Catch_RightHeldWhenItArrives()
{
    Tracker t;
    CHECK(t.Update(In(0, 0.5f), P()).ev == Ev::Tracked);
    CHECK(t.Update(In(kDt, 1.5f), P()).ev == Ev::None);                       // left the right reach
    CHECK(t.Update(Grip(In(2 * kDt, 1.5f), 1, 1.0f), P()).ev == Ev::None);    // squeezed out of reach
    CHECK(IsCatch(t.Update(Grip(In(3 * kDt, 0.6f), 1, 1.0f), P()), 1));      // arrives, still held
}

static void NoCatch_OutOfReach()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    t.Update(In(kDt, -0.5f + kReach + 0.01f), P());
    const Step s = t.Update(Grip(In(2 * kDt, -0.5f + kReach + 0.01f), 0, 1.0f), P());
    CHECK(s.ev == Ev::None);
}

static void Catch_RightEdgeImmediately()
{
    Tracker t;
    // The first tracked frame: the item is still in the right reach and the right grip is squeezed (a new press - the throw was a let-go).
    CHECK(IsCatch(t.Update(Grip(In(0, 0.5f), 1, 1.0f), P()), 1));
}

static void NoCatch_RightHeldBeforeItLeftReach()
{
    Tracker u;
    Input pre = Grip(In(-kDt, 0.5f), 1, 1.0f);
    pre.tracked = false;
    CHECK(u.Update(pre, P()).ev == Ev::None);                     // the grip was already held before tracking
    for (int k = 0; k < 20; ++k) {
        const Step s = u.Update(Grip(In(k * kDt, 0.55f), 1, 1.0f), P());   // never leaves the right reach
        CHECK(s.ev != Ev::Catch);
    }
}

static void Catch_RightHeldAfterItLeftAndCameBack()
{
    Tracker t;
    Input pre = Grip(In(-kDt, 0.5f), 1, 1.0f);
    pre.tracked = false;
    t.Update(pre, P());
    CHECK(t.Update(Grip(In(0, 0.5f), 1, 1.0f), P()).ev == Ev::Tracked);       // held, in reach, not yet out -> no catch
    CHECK(t.Update(Grip(In(kDt, 0.9f), 1, 1.0f), P()).ev == Ev::None);        // out of the right reach
    CHECK(IsCatch(t.Update(Grip(In(2 * kDt, 0.6f), 1, 1.0f), P()), 1));      // back in, still held
}

static void NoCatch_EdgeBeforeTracked()
{
    // The RIGHT hand isolates the edge rule: with the item still in its reach (never out yet) only an edge could catch.
    Tracker t;
    Input open = In(-2 * kDt, 0.5f);
    open.tracked = false;
    CHECK(t.Update(open, P()).ev == Ev::None);
    Input pre = Grip(In(-kDt, 0.5f), 1, 1.0f);   // the right press edge happens on the frame BEFORE the item is tracked
    pre.tracked = false;
    CHECK(t.Update(pre, P()).ev == Ev::None);
    CHECK(t.Update(Grip(In(0, 0.5f), 1, 1.0f), P()).ev == Ev::Tracked);       // held, not a new edge -> no catch
    CHECK(t.Update(Grip(In(kDt, 0.5f), 1, 1.0f), P()).ev == Ev::None);
}

static void NoCatch_BusyHand()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    t.Update(In(kDt, -0.45f), P());
    Input i = Grip(In(2 * kDt, -0.45f), 0, 1.0f);
    i.hand[0].busy = true;
    CHECK(t.Update(i, P()).ev == Ev::None);
}

static void BothHands_NearerCatches()
{
    Tracker t;
    Input i = At(In(0, 0.0f), 0.0f, -0.2f, 0.1f);   // left 0.20 away, right 0.10 away
    t.Update(i, P());
    Input j = Grip(Grip(i, 0, 1.0f), 1, 1.0f);
    j.tMs = kDt;
    const Step s = t.Update(j, P());
    CHECK(IsCatch(s, 1));
    CHECK(s.dist > 0.09f && s.dist < 0.11f);
}

static void Rope_NeverCatches()
{
    Tracker t;
    Input i = In(0, 0.5f);
    i.rope = true;
    CHECK(t.Update(i, P()).ev == Ev::RopeIgnored);
    for (int k = 1; k < 10; ++k) {
        Input j = Grip(In(k * kDt, -0.45f), 0, (k & 1) ? 1.0f : 0.0f);
        j.rope = true;
        CHECK(t.Update(j, P()).ev == Ev::None);   // once, never a catch
    }
}

static void Coop_NeverCatches()
{
    Tracker t;
    Input i = In(0, 0.5f);
    i.solo = false;
    CHECK(t.Update(i, P()).ev == Ev::CoopOff);
    for (int k = 1; k < 10; ++k) {
        Input j = Grip(In(k * kDt, -0.45f), 0, (k & 1) ? 1.0f : 0.0f);
        j.solo = false;
        CHECK(t.Update(j, P()).ev == Ev::None);
    }
}

static void Tracker_GoneForgets()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    Input g = In(kDt, -0.45f);
    g.gone = true;
    CHECK(t.Update(g, P()).ev == Ev::Lost);
    CHECK(t.Update(Grip(In(2 * kDt, -0.45f), 0, 1.0f), P()).ev == Ev::None);
}

static void Tracker_LandedForgets()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    Input l = In(800.0, -2.0f);
    l.flying = false;
    const Step s = t.Update(l, P());
    CHECK(s.ev == Ev::Landed);
    CHECK(s.flightMs > 799.0 && s.flightMs < 801.0);
    Input e = Grip(In(804.0, -0.45f), 0, 1.0f);   // a grip edge in reach on a later frame
    e.flying = false;
    CHECK(t.Update(e, P()).ev == Ev::None);
    CHECK(t.Update(Grip(In(808.0, -0.45f), 0, 1.0f), P()).ev == Ev::None);   // even if the byte read 1 again: forgotten
}

static void Tracker_FlyingReadFaultForgets()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    Input f = In(kDt, -0.45f);
    f.flyingOk = false;
    CHECK(t.Update(f, P()).ev == Ev::Lost);
}

static void Tracker_ExpiresAfter3s()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    CHECK(t.Update(In(2999.0, 5.0f), P()).ev == Ev::None);
    const Step s = t.Update(In(3001.0, 5.0f), P());
    CHECK(s.ev == Ev::Expired);
    CHECK(s.flightMs > 3000.0);
    CHECK(t.Update(Grip(In(3005.0, -0.45f), 0, 1.0f), P()).ev == Ev::None);
}

static void OneCatchPerThrow()
{
    Tracker t;
    t.Update(In(0, 0.5f), P());
    t.Update(In(kDt, -0.45f), P());
    CHECK(IsCatch(t.Update(Grip(In(2 * kDt, -0.45f), 0, 1.0f), P()), 0));
    CHECK(t.Update(In(3 * kDt, 0.45f), P()).ev == Ev::None);                     // left let go; still tracked by the caller
    CHECK(t.Update(Grip(In(4 * kDt, 0.45f), 1, 1.0f), P()).ev == Ev::None);      // a right edge in reach: already caught
    Input off = In(5 * kDt, 0.45f);
    off.tracked = false;
    CHECK(t.Update(off, P()).ev == Ev::None);                                     // the caller forgot it
    Input again = In(6 * kDt, 0.5f);
    again.throwMs = 6 * kDt;
    CHECK(t.Update(again, P()).ev == Ev::Tracked);                                // a new throw is tracked again
}

// A new hand-off while the old item is still tracked (the caller saw a new gen): Reset re-arms without its own Update, so a press
// edge on the new item's first tick still counts.
static void Reset_RearmsKeepingTheEdge()
{
    Tracker u;
    u.Update(In(0, 0.5f), P());
    CHECK(IsCatch(u.Update(Grip(In(kDt, -0.45f), 0, 1.0f), P()), 0));   // caught: this item is done
    CHECK(u.Update(In(2 * kDt, -0.45f), P()).ev == Ev::None);              // left let go; still done
    u.Reset();
    CHECK(IsCatch(u.Update(Grip(In(3 * kDt, -0.45f), 0, 1.0f), P()), 0)); // the new item, a new edge on its first tick
}

int main()
{
    Catch_LeftEdgeInReach();
    Catch_RightHeldWhenItArrives();
    NoCatch_OutOfReach();
    Catch_RightEdgeImmediately();
    NoCatch_RightHeldBeforeItLeftReach();
    Catch_RightHeldAfterItLeftAndCameBack();
    NoCatch_EdgeBeforeTracked();
    NoCatch_BusyHand();
    BothHands_NearerCatches();
    Rope_NeverCatches();
    Coop_NeverCatches();
    Tracker_GoneForgets();
    Tracker_LandedForgets();
    Tracker_FlyingReadFaultForgets();
    Tracker_ExpiresAfter3s();
    OneCatchPerThrow();
    Reset_RearmsKeepingTheEdge();
    std::printf("weaponcatch_logic_test: %s: %d failure(s)\n", g_fail ? "FAILED" : "PASSED", g_fail);
    return g_fail;
}
