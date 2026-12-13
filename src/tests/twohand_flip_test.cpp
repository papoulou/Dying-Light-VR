// Standalone unit test for the RIGHT support hand (src_beta/src/ovr2xr/twohand_mirror.h PlaneNow / VirtualLeft / StandardRight / PinRight)
// - NOT part of the DLL build (F5b stage 2, trace docs/traces/20261212_1030_f5b2_flip_and_rifle_grips.md). Every two-hand hold the game
// has (Jay's six rifles, the shotgun rows, the pistol) is solved once for the LEFT hand with TwoHandLeftPin's functions and once for the
// RIGHT with the flipped ones: the right hand must be the left one's exact mirror on the gun's plane, whatever the two controllers, the
// two grip calibrations and the hand-angle dials are. Exit code = number of failures.
#include "twohand_mirror.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "lid_item_poses.inc"
#include "twohand_melee.inc"
#include "twohand_pistol.inc"
#include "twohand_rifle.inc"
#include "twohand_shotgun.inc"
#include "wieldmirror_vectors.inc"

using namespace dlvr::twohand;
namespace thm = dlvr::thm;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

static const float kPalmHh[3] = { -0.0460f, 0.0040f, -0.0027f };                                              // twohand.cpp kPalmFromHandholder
static const float kHhL[12] = { 1, 0, 0, 0.09625f, 0, 1, 0, 0.0f, 0, 0, 1, -0.02377f };                       // [HANDHOLDER L] LATCHED, run MH1
static const float kGripL[9] = { +0.328000f, -0.930516f, -0.162968f, -0.786322f, -0.364533f, +0.498814f, -0.523561f, -0.035465f, -0.851251f };
static const float kRestL[9] = { 0.9714f, -0.1429f, 0.1895f, -0.1491f, 0.2539f, 0.9557f, -0.1847f, -0.9566f, 0.2253f };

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
static void Rot(float ax, float ay, float az, float out[9])
{
    const float h = 0.5f * 0.0174532925f;
    Q4 q{ std::sin(ax * h), 0, 0, std::cos(ax * h) };
    q = QMul(Q4{ 0, std::sin(ay * h), 0, std::cos(ay * h) }, q);
    q = QMul(Q4{ 0, 0, std::sin(az * h), std::cos(az * h) }, q);
    QToMat3(QNorm(q), out);
}
static Xf Make(float ax, float ay, float az, float x, float y, float z)
{
    Xf o{};
    Rot(ax, ay, az, o.R);
    o.t[0] = x; o.t[1] = y; o.t[2] = z;
    return o;
}
static bool Drawn34(const float cWorld[9], const float grip[9], const float post[9], const float wrist[3], float out[12])
{
    float postO[9], cg[9], d[9];
    Xf h{};
    if (!Ortho3(post, postO)) { return false; }
    M3Mul(cWorld, grip, cg);
    M3Mul(cg, postO, d);
    if (!Ortho3(d, h.R)) { return false; }
    for (int i = 0; i < 3; ++i) { h.t[i] = wrist[i]; }
    thm::To34(h, out);
    return true;
}

struct Hold { const char* name; Q4 q; float palm[3]; };

static double g_worstA = 0, g_worstD = 0, g_worstV = 0, g_worstVA = 0, g_minOwn = 1e9;

// one hold, one arrangement: the left solve (TwoHandLeftPin's order) vs the flipped one
static void One(const Hold& h, int n)
{
    const float k = static_cast<float>(n);
    const Xf lead = Make(15.0f * k, -40.0f * k + 10.0f, 25.0f * k, 0.3f * k, 1.2f + 0.1f * k, -0.5f * k);
    const Xf rel0 = Make(5.0f, 12.0f * k, -8.0f, 0.02f, 0.06f, -0.31f);   // holderl in the lead frame
    const Xf mir = Make(88.0f, 3.0f + 20.0f * k, 91.0f, 0.004f, -0.02f, 0.01f);   // the Holder in the lead frame - any rigid frame
    const Xf rel = OffsetRel(rel0, h.palm);
    float ctlL[9], ctlR[9], dialL[9], dialR[9], postL[9], postR[9], gripR[9];
    Rot(70.0f * k, -110.0f, 35.0f, ctlL);
    Rot(-20.0f, 55.0f * k, 130.0f, ctlR);
    Rot(4.0f * k, -9.0f * k, 7.0f, dialL);
    Rot(-11.0f, 6.0f * k, 3.0f * k, dialR);
    Rot(-60.0f, 25.0f, 140.0f, gripR);
    M3Mul(kRestL, dialL, postL);
    M3Mul(kRestL, dialR, postR);   // any rotation: the pin inverts it

    Xf rf = lead;
    CHECK(Ortho3(lead.R, rf.R));
    const Xf fr0 = XfMul(rf, rel);
    float fr[9], cL[9], handL[12];
    PinOut pL{};
    const char* why = "";
    CHECK(Ortho3(fr0.R, fr) && StandardCWorld(fr, h.q, kGripL, postL, cL));
    CHECK(PinLeftHand(lead, rel, kHhL, kPalmHh, kGripL, postL, cL, &pL, &why));
    CHECK(Drawn34(cL, kGripL, postL, pL.wristPos, handL));

    float W[12], cR[9], handR[12], want[12];
    PinOut pR{};
    CHECK(thm::PlaneNow(lead, mir, W));
    CHECK(thm::StandardRight(W, fr, h.q, gripR, postR, cR));
    CHECK(thm::PinRight(W, lead, rel, kHhL, kPalmHh, gripR, postR, cR, &pR, &why));
    CHECK(Drawn34(cR, gripR, postR, pR.wristPos, handR));
    thm::Hand34(W, handL, kWmHandC, want);
    g_worstA = std::fmax(g_worstA, AngDeg(handR, want));
    g_worstD = std::fmax(g_worstD, DistMm(handR, want));
    (void)ctlL; (void)ctlR;

    // the controller's own rotation must not survive a full blend (t = 1) on the right either
    float bl[9];
    SlerpM3(ctlR, cR, 1.0f, bl);
    for (int i = 0; i < 9; ++i) { CHECK(std::fabs(bl[i] - cR[i]) < 2e-4f); }

    // the feed's virtual left hand: from the right's drawn socket (hand x the right's OWN handholder = the left's through kWmChh) back
    // to the left hand's drawn basis and its handholder
    float hhR34[12], iC[12], t34[12], sockL[12], sockR[12];
    dlvr::wm::InvOrtho34(kWmChh, iC);
    dlvr::wm::Mul34(handL, kHhL, sockL);        // S_L
    dlvr::wm::Mul34(W, sockL, t34);
    dlvr::wm::Mul34(t34, iC, sockR);            // S_R = W S_L inv(C_D) - stage 1's socket mirror
    const float dR[9] = { sockR[0], sockR[1], sockR[2], sockR[4], sockR[5], sockR[6], sockR[8], sockR[9], sockR[10] };
    const float aR[3] = { sockR[3], sockR[7], sockR[11] };
    float dL[9], aL[3];
    thm::VirtualLeft(W, dR, aR, dL, aL);
    const float back[12] = { dL[0], dL[1], dL[2], aL[0], dL[3], dL[4], dL[5], aL[1], dL[6], dL[7], dL[8], aL[2] };
    g_worstVA = std::fmax(g_worstVA, AngDeg(back, sockL));
    g_worstV = std::fmax(g_worstV, DistMm(back, sockL));

    // NEGATIVE: pinning with the right hand's OWN handholder (the plan's first form) must miss by its known 3-5 mm
    float iH[12];
    dlvr::wm::InvOrtho34(handR, iH);
    dlvr::wm::Mul34(iH, sockR, hhR34);          // the right's own r_handholder local
    float palmR[3];
    thm::PalmToRight(kPalmHh, palmR);
    Xf tgt{ { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, { 0, 0, 0 } };
    thm::Point(W, fr0.t, tgt.t);
    const Xf id{ { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, { 0, 0, 0 } };
    PinOut pOwn{};
    CHECK(PinLeftHand(tgt, id, hhR34, palmR, gripR, postR, cR, &pOwn, &why));
    const float ow[12] = { 1, 0, 0, pOwn.wristPos[0], 0, 1, 0, pOwn.wristPos[1], 0, 0, 1, pOwn.wristPos[2] };
    g_minOwn = std::fmin(g_minOwn, DistMm(ow, want));
}

static void Degenerate()
{
    Xf bad{};   // all zero
    const Xf mir = Make(0, 0, 0, 0, 0, 0);
    float W[12];
    CHECK(!thm::PlaneNow(bad, mir, W));
}

int main()
{
    static_assert(kRifleGripsN == 6, "one row per rifle body");
    int holds = 0;
    for (int n = 0; n < 5; ++n) {
        for (unsigned i = 0; i < kRifleGripsN; ++i) {
            const RifleGrip& g = kRifleGrips[i];
            One({ g.body, { g.q[0], g.q[1], g.q[2], g.q[3] }, { g.palm[0], g.palm[1], 0.03f * static_cast<float>(n) } }, n);
            ++holds;
        }
        for (unsigned i = 0; i < kShotgunStdN; ++i) {
            const ShotgunStd& s = kShotgunStd[i];
            One({ s.mesh, { s.q[0], s.q[1], s.q[2], s.q[3] }, { s.palm[0], s.palm[1], s.palm[2] } }, n);
            ++holds;
        }
        One({ "pistol", { kPistolHold.q[0], kPistolHold.q[1], kPistolHold.q[2], kPistolHold.q[3] },
              { kPistolHold.palm[0], kPistolHold.palm[1], kPistolHold.palm[2] } }, n);
        ++holds;
    }
    Degenerate();
    std::printf("%d holds: the right hand vs the left's mirror worst %.4f mm / %.4f deg | virtual left hand worst %.4f mm / %.4f deg | "
                "NEGATIVE own handholder misses by at least %.2f mm\n", holds, g_worstD, g_worstA, g_worstV, g_worstVA, g_minOwn);
    CHECK(g_worstD < 0.1 && g_worstA < 0.1);
    CHECK(g_worstV < 0.1 && g_worstVA < 0.1);
    CHECK(g_minOwn > 3.0);

    // the fingers: the pass builds the left pin's authored local from the RIGHT authored pin (wm::Finger), runs the left path, and
    // mirrors the result back - unchanged fingers must come back as the right's own
    double fA = 0, fD = 0;
    for (const auto& v : kWmVecs) {
        for (int j = 0; j < kWmPinCount; ++j) {
            float L[12], R[12];
            dlvr::wm::Finger(j, v.pinR[j], L);
            thm::FingerToRight(j, L, R);
            fA = std::fmax(fA, AngDeg(R, v.pinR[j]));
            fD = std::fmax(fD, DistMm(R, v.pinR[j]));
        }
    }
    std::printf("fingers there and back worst %.4f deg / %.4f mm\n", fA, fD);
    CHECK(fA < 0.1 && fD < 0.1);

    // the finger tables refuse for the SESSION when an authored pin is > 0.02 off the rest they were built on: the RIGHT hand's
    // authored rest, mirrored, must be the LEFT's (kLidPinRest = both hands' authored pins, kMeleeFingers = the tables' own rest)
    float worst = 0.0f, worstM = 0.0f, worstRaw = 0.0f;
    int matched = 0;
    for (int j = 0; j < kLidPinCount; ++j) {
        const float* r = kLidPinRest[0][j];
        const float R[12] = { r[0], r[1], r[2], 0, r[3], r[4], r[5], 0, r[6], r[7], r[8], 0 };
        float L[12];
        dlvr::wm::Finger(j, R, L);
        const float l9[9] = { L[0], L[1], L[2], L[4], L[5], L[6], L[8], L[9], L[10] };
        worst = std::fmax(worst, MaxAbsDiff(l9, kLidPinRest[1][j], 9));
        worstRaw = std::fmax(worstRaw, MaxAbsDiff(r, kLidPinRest[1][j], 9));
        for (unsigned m = 0; m < kMeleeFingersN; ++m) {
            if (std::strcmp(kMeleeFingers[m].name, kLidPinName[1][j]) != 0) { continue; }
            ++matched;
            worstM = std::fmax(worstM, MaxAbsDiff(l9, kMeleeFingers[m].rest, 9));
        }
    }
    std::printf("right rest mirrored vs the left rest: worst %.5f, vs the finger tables' rest %.5f over %d pins (limit 0.02) | "
                "NEGATIVE not mirrored %.3f\n", worst, worstM, matched, worstRaw);
    CHECK(worst < 0.02f && worstM < 0.02f && matched == 16);
    CHECK(worstRaw > 0.02f);
    std::printf("%d failures\n", g_fail);
    return g_fail;
}
