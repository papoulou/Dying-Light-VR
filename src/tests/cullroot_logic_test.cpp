// cullroot_logic_test - the left-held gun's object goes onto l_handholder and back (trace docs/traces/20261212_1540_f5b3_left_gun_cull_root.md).
#include "../ovr2xr/cullroot_logic.h"

#include <cstdio>

using namespace dlvr::cullroot;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static In Base()
{
    In in{};
    in.want = false;
    in.active = false;
    in.sameItem = true;
    in.sameBody = true;
    in.stillOn = true;
    in.namesOk = true;
    in.refused = false;
    return in;
}

// nothing held left, nothing carried: no call, ever (no gun left = today)
static void NoGunLeftNoCall()
{
    In in = Base();
    CHECK(Decide(in) == Act::None);
    in.sameItem = false;
    in.sameBody = false;
    in.stillOn = false;
    CHECK(Decide(in) == Act::None);
}

// a gun held left and not carried: take it - unless the names did not check or this item was already refused
static void TakeOnce()
{
    In in = Base();
    in.want = true;
    CHECK(Decide(in) == Act::Take);
    in.namesOk = false;
    CHECK(Decide(in) == Act::None);
    in.namesOk = true;
    in.refused = true;
    CHECK(Decide(in) == Act::None);
}

// carried: the item or the body changed -> forget with no call (the old object may be gone), whatever is wanted
static void ChangedIsForgotten()
{
    In in = Base();
    in.active = true;
    in.want = true;
    in.sameItem = false;
    CHECK(Decide(in) == Act::Forget);
    in.want = false;
    CHECK(Decide(in) == Act::Forget);
    in.sameItem = true;
    in.sameBody = false;
    CHECK(Decide(in) == Act::Forget);
}

// carried, the same item still held: the wield ended -> give back; the game moved it -> attach again; else nothing
static void SameItem()
{
    In in = Base();
    in.active = true;
    in.want = false;
    CHECK(Decide(in) == Act::GiveBack);
    in.want = true;
    CHECK(Decide(in) == Act::None);
    in.stillOn = false;
    CHECK(Decide(in) == Act::Retake);
}

// the box's turn on l_handholder: 180 deg about Z (the barrel), a proper rotation - scratch/cull_box_survey.py's REL = inv(Pl) x inv(C) x Pr x F0
static void BoxTurnIsHalfTurnAboutZ()
{
    const float* m = kBoxTurn;
    const float want[12] = { -1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0 };
    float worst = 0.0f;
    for (int k = 0; k < 12; ++k) { const float d = m[k] - want[k]; worst = d > worst ? d : (-d > worst ? -d : worst); }
    CHECK(worst <= 1e-6f);
    const double det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
    CHECK(det > 0.9999 && det < 1.0001);   // a rotation, never a mirror (the mesh would draw inside out)
}

// the exact box: rel such that l_handholder x (rel x found) = the drawn holder with a unit basis - for a scaled holder, a non-identity found
// local and a skewed-free but turned / moved hand-holder. Control: kBoxTurn misses the same target.
static void ExactRelPutsTheBoxOnTheGun()
{
    const float c = 0.6f, s = 0.8f;
    const float W35[12] = { c, -s, 0, 0.31f, s, c, 0, -0.42f, 0, 0, 1, 1.05f };             // the hand-holder: turned 53 deg about Z, moved
    const float Hd[12] = { 0, 0, 1.7f, 0.12f, 0, 1.7f, 0, 0.05f, -1.7f, 0, 0, 0.98f };      // the drawn holder: turned 90 deg about Y, scale 1.7
    const float found[12] = { 1, 0, 0, 0.01f, 0, 0, -1, 0.02f, 0, 1, 0, -0.03f };          // the object's own local as found (turned 90 about X)
    float rel[12], local[12], world[12];
    CHECK(ExactRel(W35, Hd, found, rel));
    dlvr::handcarry::ComposeLocal(rel, found, local);
    dlvr::handcarry::ComposeLocal(W35, local, world);
    float worst = 0.0f;
    for (int r = 0; r < 3; ++r) {
        for (int k = 0; k < 3; ++k) {
            const float want = Hd[4 * r + k] / 1.7f;   // unit basis
            const float d = world[4 * r + k] - want;
            worst = d > worst ? d : (-d > worst ? -d : worst);
        }
        const float d = world[4 * r + 3] - Hd[4 * r + 3];
        worst = d > worst ? d : (-d > worst ? -d : worst);
    }
    std::printf("ExactRel: the box lands on the drawn holder within %.2e\n", worst);
    CHECK(worst <= 1e-5f);
    dlvr::handcarry::ComposeLocal(kBoxTurn, found, local);
    dlvr::handcarry::ComposeLocal(W35, local, world);
    float miss = 0.0f;
    for (int r = 0; r < 3; ++r) { const float d = world[4 * r + 3] - Hd[4 * r + 3]; miss += d * d; }
    CHECK(miss > 0.01f);   // control: the constant turn does not put it there
    const float bad[12] = {};
    CHECK(!ExactRel(bad, Hd, found, rel));   // a degenerate hand-holder refuses
}

int main()
{
    BoxTurnIsHalfTurnAboutZ();
    ExactRelPutsTheBoxOnTheGun();
    NoGunLeftNoCall();
    TakeOnce();
    ChangedIsForgotten();
    SameItem();
    std::printf("cullroot_logic_test: %d failure(s)\n", g_fail);
    return g_fail ? 1 : 0;
}
