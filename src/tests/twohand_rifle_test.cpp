// Standalone unit test for src_beta/src/ovr2xr/twohand_rifle.inc (tools/twohand_rifle.py) - NOT part of the DLL build (F5b stage 2,
// trace docs/traces/20261212_1000_f5b2_rifle_grip_rows.md). The ROUND TRIP: each of Jay's six fitted rifle grips, run through the
// runtime's own functions in TwoHandLeftPin's order, must land on the hand BLENDER read back - the hand, and every finger joint -
// within 0.1 mm / 0.1 deg, whatever the hand-angle dials, the controller's angle and the gun's placement are.
// Exit code = number of failures.
#include "twohand_logic.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "twohand_rifle.inc"
#include "data/twohand_rifle_check.inc"

using namespace dlvr::twohand;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

// twohand.cpp's constants (kPalmFromHandholder :437, kRifleLeftStd :269) and boneblend.cpp kGripBaked[LEFT] :3571 / calibraw_logic.h
// kRestAuthored[LEFT] :24 - the two rotations the live left solve multiplies on (disk: rig_grip_use_baked=1, rig_grip_compose_rest=1)
static const float kPalmHh[3] = { -0.0460f, 0.0040f, -0.0027f };
static const Q4 kTodayStd = { 0.2015f, -0.5707f, 0.7529f, 0.2587f };
static const float kGripL[9] = { +0.328000f, -0.930516f, -0.162968f, -0.786322f, -0.364533f, +0.498814f, -0.523561f, -0.035465f, -0.851251f };
static const float kRestL[9] = { 0.9714f, -0.1429f, 0.1895f, -0.1491f, 0.2539f, 0.9557f, -0.1847f, -0.9566f, 0.2253f };

// the angle between two rotations (3x4 rows), doubles, atan2 form; the distance between their translations
static double AngDeg(const float* a, const float* b)
{
    double R[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            R[r][c] = static_cast<double>(a[4 * r]) * b[4 * c] + static_cast<double>(a[4 * r + 1]) * b[4 * c + 1] +
                      static_cast<double>(a[4 * r + 2]) * b[4 * c + 2];
        }
    }
    const double s = std::sqrt((R[2][1] - R[1][2]) * (R[2][1] - R[1][2]) + (R[0][2] - R[2][0]) * (R[0][2] - R[2][0]) +
                               (R[1][0] - R[0][1]) * (R[1][0] - R[0][1])) / 2.0;
    return std::atan2(s, (R[0][0] + R[1][1] + R[2][2] - 1.0) / 2.0) * 57.29577951308232;
}
static double DistMm(const float* a, const float* b)
{
    const double dx = a[3] - b[3], dy = a[7] - b[7], dz = a[11] - b[11];
    return std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0;
}
static Xf ToXf(const float m[12])
{
    return { { m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10] }, { m[3], m[7], m[11] } };
}
static void To34(const Xf& x, float m[12])
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { m[4 * r + c] = x.R[3 * r + c]; }
        m[4 * r + 3] = x.t[r];
    }
}
static void Rot(float ax, float ay, float az, float out[9])   // about x, then y, then z (degrees)
{
    Q4 q{ 0, 0, 0, 1 };
    const float h = 0.5f * 0.0174532925f;
    q = QMul(Q4{ std::sin(ax * h), 0, 0, std::cos(ax * h) }, q);
    q = QMul(Q4{ 0, std::sin(ay * h), 0, std::cos(ay * h) }, q);
    q = QMul(Q4{ 0, 0, std::sin(az * h), std::cos(az * h) }, q);
    QToMat3(QNorm(q), out);
}

// One pinned left solve, TwoHandLeftPin's order (twohand.cpp :926-1035), fully blended in (t = 1): the hand bone as DRAWN.
static bool PinnedHand(const Xf& right, const Xf& hl, float slide, const float palm2[2], Q4 stdQ, const float hh12[12],
                       const float grip[9], const float post[9], const float controller[9], float hand12[12])
{
    Xf rel{};
    if (!LatchRel(right, hl, &rel)) { return false; }
    rel = SlideRel(rel, slide);
    const float o[3] = { palm2[0], palm2[1], 0.0f };
    rel = OffsetRel(rel, o);
    Xf rf = right;
    Ortho3(right.R, rf.R);
    const Xf fr0 = XfMul(rf, rel);
    float fr[9], cStd[9], cWorld[9];
    if (!Ortho3(fr0.R, fr) || !StandardCWorld(fr, stdQ, grip, post, cStd)) { return false; }
    SlerpM3(controller, cStd, 1.0f, cWorld);
    PinOut p{};
    const char* why = "";
    if (!PinLeftHand(right, rel, hh12, kPalmHh, grip, post, cWorld, &p, &why)) { std::printf("pin refused: %s\n", why); return false; }
    float postO[9], cg[9], drawn[9];
    Ortho3(post, postO);
    M3Mul(cWorld, grip, cg);
    M3Mul(cg, postO, drawn);
    Xf h{};
    if (!Ortho3(drawn, h.R)) { return false; }
    for (int i = 0; i < 3; ++i) { h.t[i] = p.wristPos[i]; }
    To34(h, hand12);
    return true;
}

static const RifleGripCheck* CheckOf(const char* body)
{
    for (const RifleGripCheck& c : kRifleGripCheck) { if (std::strcmp(c.body, body) == 0) { return &c; } }
    return nullptr;
}
static Q4 RowQ(const RifleGrip& g) { return { g.q[0], g.q[1], g.q[2], g.q[3] }; }

// every finger joint as drawn: parent world x the runtime's FingerBlend (rotation = the row, translation = the AUTHORED pin's)
static void FingerWorlds(const RifleGrip& g, const RifleGripCheck& c, const float hand12[12], float out[17][12])
{
    for (int j = 0; j < 17; ++j) {
        float loc[12];
        FingerBlend(c.rest[j], j == 0 ? g.palm1 : g.fingers16[j - 1], 1.0f, loc);
        const Xf parent = ToXf(c.parent[j] < 0 ? hand12 : out[c.parent[j]]);
        To34(XfMul(parent, ToXf(loc)), out[j]);
    }
}

struct Case { const char* name; float ctl[3]; float dial[3]; };
static const Case kCases[] = {
    { "Jay's disk (dials 0)", { 0, 0, 0 }, { 0, 0, 0 } },
    { "controller turned", { 70, -110, 35 }, { 0, 0, 0 } },
    { "hand-angle dials 12 / -9 / 20", { -25, 60, 10 }, { 12, -9, 20 } },
};

static void RoundTrip()
{
    static_assert(kRifleGripsN == 6, "one row per rifle body");
    for (unsigned i = 0; i < kRifleGripsN; ++i) {
        const RifleGrip& g = kRifleGrips[i];
        const RifleGripCheck* c = CheckOf(g.body);
        CHECK(c != nullptr);
        if (!c) { continue; }
        double hA = 0, hD = 0, fA = 0, fD = 0;
        int fWorst = 0;
        for (const Case& k : kCases) {
            for (int placed = 0; placed < 3; ++placed) {
                // the gun somewhere else in the world: the same rigid move on holderl and on the reference
                Xf M{};
                Rot(40.0f * placed, -65.0f * placed, 25.0f * placed, M.R);
                M.t[0] = 0.4f * placed; M.t[1] = 1.3f * placed; M.t[2] = -0.7f * placed;
                const Xf hl = XfMul(M, ToXf(c->holderl));
                Xf right{};
                Rot(13.0f, 47.0f * placed, -80.0f, right.R);
                right.t[0] = hl.t[0] + 0.05f; right.t[1] = hl.t[1] - 0.09f; right.t[2] = hl.t[2] + 0.3f;
                float ctl[9], dial[9], post[9], hand[12], want[12];
                Rot(k.ctl[0], k.ctl[1], k.ctl[2], ctl);
                Rot(k.dial[0], k.dial[1], k.dial[2], dial);
                M3Mul(kRestL, dial, post);
                const bool ok = PinnedHand(right, hl, c->along, g.palm, RowQ(g), c->hh, kGripL, post, ctl, hand);
                CHECK(ok);
                if (!ok) { continue; }
                To34(XfMul(M, ToXf(c->hand)), want);
                hA = std::fmax(hA, AngDeg(hand, want));
                hD = std::fmax(hD, DistMm(hand, want));
                float pins[17][12];
                FingerWorlds(g, *c, hand, pins);
                for (int j = 0; j < 17; ++j) {
                    float w[12];
                    To34(XfMul(M, ToXf(c->pins[j])), w);
                    fA = std::fmax(fA, AngDeg(pins[j], w));
                    const double d = DistMm(pins[j], w);
                    if (d > fD) { fD = d; fWorst = j; }
                }
            }
        }
        std::printf("%-14s hand %.4f mm / %.4f deg | 17 finger joints %.4f mm (joint %d) / %.4f deg  [bar 0.1 / 0.1]\n", g.body, hD, hA, fD,
                    fWorst, fA);
        CHECK(hA <= 0.1 && hD <= 0.1);
        CHECK(fA <= 0.1 && fD <= 0.1);
    }
}

// the slide (Jay "Keep the slide"): grabbing elsewhere on the strip moves the hand along the barrel only - same angle, same across / up
static void SlideMovesAlongOnly()
{
    double wA = 0, wOff = 0, wAlong = 0;
    for (unsigned i = 0; i < kRifleGripsN; ++i) {
        const RifleGrip& g = kRifleGrips[i];
        const RifleGripCheck* c = CheckOf(g.body);
        if (!c) { continue; }
        const Xf hl = ToXf(c->holderl);
        Xf right{};
        Rot(13.0f, 20.0f, -80.0f, right.R);
        float ctl[9], a[12], b[12], fr[9];
        Rot(0, 0, 0, ctl);
        Ortho3(hl.R, fr);
        CHECK(PinnedHand(right, hl, -0.065f, g.palm, RowQ(g), c->hh, kGripL, kRestL, ctl, a));
        CHECK(PinnedHand(right, hl, +0.065f, g.palm, RowQ(g), c->hh, kGripL, kRestL, ctl, b));
        const double d[3] = { b[3] - a[3], b[7] - a[7], b[11] - a[11] };
        double l[3];
        for (int k = 0; k < 3; ++k) { l[k] = fr[k] * d[0] + fr[3 + k] * d[1] + fr[6 + k] * d[2]; }
        wA = std::fmax(wA, AngDeg(a, b));
        wOff = std::fmax(wOff, 1000.0 * std::sqrt(l[0] * l[0] + l[1] * l[1]));
        wAlong = std::fmax(wAlong, std::fabs(1000.0 * l[2] - 130.0));
    }
    std::printf("slide end to end: angle %.4f deg, sideways %.4f mm, along off by %.4f mm\n", wA, wOff, wAlong);
    CHECK(wA <= 0.1 && wOff <= 0.1 && wAlong <= 0.1);
}

// NEGATIVE: the traps Jay named must be SEEN by this compare, on every body
static void TrapsMiss()
{
    for (unsigned i = 0; i < kRifleGripsN; ++i) {
        const RifleGrip& g = kRifleGrips[i];
        const RifleGripCheck* c = CheckOf(g.body);
        if (!c) { continue; }
        const Xf hl = ToXf(c->holderl);
        Xf right{};
        Rot(13.0f, 20.0f, -80.0f, right.R);
        float ctl[9], h[12];
        Rot(0, 0, 0, ctl);
        // today's rig_two_hand_rifle_palm_x/y_cm (2 / -1.2) ADDED to the row -> about 23.3 mm off
        const float added[2] = { g.palm[0] + 0.02f, g.palm[1] - 0.012f };
        CHECK(PinnedHand(right, hl, c->along, added, RowQ(g), c->hh, kGripL, kRestL, ctl, h));
        const double dAdd = DistMm(h, c->hand);
        CHECK(dAdd > 20.0);
        // today's standard angle instead of the row's
        CHECK(PinnedHand(right, hl, c->along, g.palm, kTodayStd, c->hh, kGripL, kRestL, ctl, h));
        const double aStd = AngDeg(h, c->hand);
        CHECK(aStd > 1.0);
        // another body's row
        const RifleGrip& n = kRifleGrips[(i + 1) % kRifleGripsN];
        CHECK(PinnedHand(right, hl, c->along, n.palm, RowQ(n), c->hh, kGripL, kRestL, ctl, h));
        const double dN = DistMm(h, c->hand), aN = AngDeg(h, c->hand);
        CHECK(dN > 0.1 || aN > 0.1);
        std::printf("%-14s traps seen: old offset added %.1f mm | old angle %.1f deg | next body's row %.1f mm / %.1f deg\n", g.body, dAdd, aStd,
                    dN, aN);
    }
}

static void ModelMap()
{
    static const char* const want[][2] = { { "wn_rifle_a", "rifle_a" }, { "wn_rifle_b", "rifle_b" }, { "wn_rifle_b_reddot", "rifle_b" },
        { "wn_rifle_retrowave", "rifle_b" }, { "wn_rifle_c", "rifle_c" }, { "wn_rifle_comando", "rifle_comando" },
        { "wn_rifle_d", "rifle_d" }, { "wn_rifle_rust", "rifle_rust" } };
    static_assert(kRifleGripModelsN == 8, "one entry per rifle model");
    for (const auto& w : want) {
        // the game's spelling goes through NormMesh first, as TwoHandClassifyItem does
        char raw[64], norm[64];
        std::snprintf(raw, sizeof(raw), "%s_hq.msh", w[0]);
        CHECK(NormMesh(raw, norm, sizeof(norm)));
        int row = -1;
        for (const RifleGripModel& m : kRifleGripModels) { if (std::strcmp(m.mesh, norm) == 0) { row = m.row; } }
        CHECK(row >= 0 && row < static_cast<int>(kRifleGripsN));
        if (row >= 0) { CHECK(std::strcmp(kRifleGrips[row].body, w[1]) == 0); }
    }
}

int main()
{
    RoundTrip();
    SlideMovesAlongOnly();
    TrapsMiss();
    ModelMap();
    std::printf("%d failures\n", g_fail);
    return g_fail;
}
