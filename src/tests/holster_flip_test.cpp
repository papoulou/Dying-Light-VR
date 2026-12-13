// Standalone unit test for holster_flip.h - NOT part of the DLL build.
// docs/superpowers/plans/2026-12-12-f5b-stage3-build1-left-reload-holsters.md Task 3. Exit code = number of failures.
#include "holster_flip.h"

#include <cstdio>

using namespace dlvr::holster;
using namespace dlvr::holster::place;
using namespace dlvr::holster::flip;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

static bool Is(const Use& u, int place, int hand, bool mirror) { return u.place == place && u.hand == hand && u.mirrorX == mirror; }

static void UseTable()
{
    CHECK(Is(UseOf(kWeaponSwitch, false), kShoulder, 0, false));
    CHECK(Is(UseOf(kItemSwap, false), kRHip, 0, false));
    CHECK(Is(UseOf(kPouch, false), kLHip, 1, false));
    CHECK(Is(UseOf(kHeal, false), kLChest, 1, false));
    CHECK(Is(UseOf(kTorch, false), kHead, 1, false));
    CHECK(Is(UseOf(kWeaponSwitch, true), kShoulder, 1, true));
    CHECK(Is(UseOf(kItemSwap, true), kLHip, 1, false));
    CHECK(Is(UseOf(kPouch, true), kRHip, 0, false));
    CHECK(Is(UseOf(kHeal, true), kLChest, 0, true));
    CHECK(Is(UseOf(kTorch, true), kHead, 0, true));
}

static void PlaceTable()
{
    for (int f = 0; f < 2; ++f) {
        int seen = 0;
        for (int j = 0; j < kJobs; ++j) {
            const Use u = UseOf(static_cast<Job>(j), f != 0);
            const Use p = UseOfPlace(u.place, f != 0);
            CHECK(Is(p, u.place, u.hand, u.mirrorX));
            CHECK(JobAt(u.place, f != 0) == static_cast<Job>(j));
            seen |= 1 << u.place;
        }
        CHECK(seen == (1 << kZones) - 1);   // every place carries exactly one job
        CHECK(UseOfPlace(kRHip, f != 0).hand == 0);
        CHECK(UseOfPlace(kLHip, f != 0).hand == 1);
    }
    // not flipped = the hands the placement page and the rings use today
    for (int z = 0; z < kZones; ++z) { CHECK(UseOfPlace(z, false).hand == HandOf(z)); CHECK(!UseOfPlace(z, false).mirrorX); }
}

static void FlipWaits()
{
    for (int n = 0; n < 2; ++n) {
        for (int w = 0; w < 2; ++w) {
            const bool now = n != 0, want = w != 0;
            CHECK(StepSide(now, want, false, false) == want);
            CHECK(StepSide(now, want, true, false) == now);    // a press / a wheel going on finishes on its own side
            CHECK(StepSide(now, want, false, true) == false);  // placing a holster: the normal layout, at once
            CHECK(StepSide(now, want, true, true) == false);
        }
    }
}

static Input In(const Vec3& local, float squeeze)
{
    Input in{};
    in.squeezeActive = true;
    in.squeeze = squeeze;
    in.poseOk = true;
    in.local = local;
    return in;
}

static void HeldGripAcrossFlip()
{
    const Params p{ { -0.19f, -0.09f, 0.02f }, 0.15f };
    Machine m;   // what the change of sides leaves
    Step s = m.Update(In(p.centre, 0.9f), p);
    CHECK(m.state() == Press::Normal);
    CHECK(!s.pressHolster && !s.suppressR1);
    s = m.Update(In(p.centre, 0.9f), p);
    CHECK(m.state() == Press::Normal);
    s = m.Update(In(p.centre, 0.0f), p);
    CHECK(m.state() == Press::Idle && !s.releaseSwitch);
    s = m.Update(In(p.centre, 0.9f), p);
    CHECK(m.state() == Press::Holster && s.pressHolster && s.suppressR1);
}

// The placements on Jay's disk, read from dlvr/ovr2xr.txt on 2026-12-12.
static Params Jays(int z)
{
    switch (z) {
        case kShoulder: return { { 0.193221f, -0.0894318f, 0.0185206f }, 0.15f };
        case kRHip:     return { { 0.31462f, -0.785455f, 0.0280918f }, 0.15f };
        case kLHip:     return { { -0.337747f, -0.846584f, 0.0105591f }, 0.15f };
        case kHead:     return { { -0.144828f, -0.00603437f, 0.0171553f }, 0.10f };
        default:        return { { -0.109611f, -0.340171f, -0.0755213f }, 0.08f };
    }
}

// Pairs of one hand whose exit spheres touch, for the set in use.
static int Overlaps(bool flipped, float healR)
{
    Params p[kJobs];
    int hand[kJobs];
    for (int j = 0; j < kJobs; ++j) {
        const Use u = UseOf(static_cast<Job>(j), flipped);
        Params z = Jays(u.place);
        if (j == kHeal) { z.radius = healR; }
        p[j] = InUse(z, u);
        hand[j] = u.hand;
    }
    int n = 0;
    for (int a = 0; a < kJobs; ++a) {
        for (int b = a + 1; b < kJobs; ++b) { n += hand[a] == hand[b] && ZonesOverlap(p[a], p[b]); }
    }
    return n;
}

static void JaysPlacements()
{
    CHECK(Overlaps(false, 0.08f) == 0);
    CHECK(Overlaps(true, 0.08f) == 0);
    CHECK(Overlaps(true, 0.40f) > 0);   // control: the test can see an overlap
    // a mirrored centre is the same place on the other side of the body
    const Params s = InUse(Jays(kShoulder), UseOf(kWeaponSwitch, true));
    CHECK(s.centre.x == -0.193221f && s.centre.y == -0.0894318f && s.centre.z == 0.0185206f && s.radius == 0.15f);
    const Params n = InUse(Jays(kShoulder), UseOf(kWeaponSwitch, false));
    CHECK(n.centre.x == 0.193221f && n.radius == 0.15f);
}

int main()
{
    UseTable();
    PlaceTable();
    FlipWaits();
    HeldGripAcrossFlip();
    JaysPlacements();
    std::printf("holster_flip_test: %d failure(s)\n", g_fail);
    return g_fail;
}
