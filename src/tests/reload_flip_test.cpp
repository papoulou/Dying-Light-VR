// Standalone unit test for the manual reload done by the RIGHT hand on a gun wielded LEFT (src_beta/src/ovr2xr/reload_flip.h) - NOT part
// of the DLL build (F5b stage 3, trace docs/traces/20261212_1100_f5b3_flip_math.md). The reload runs on a virtual left hand (the right one
// mirrored on the gun's plane); what it holds is drawn W x M x S. Every seat, chamber and approved hand row the build 1 guns use is run
// through it in a gun world that is not axis-aligned. Exit code = number of failures.
#include "reload_flip.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "dbarrel_hands.h"
#include "reload_guns.h"
#include "reload_hands.h"

using namespace dlvr;
using reload::Family;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

static double Det(const float* m)
{
    return static_cast<double>(m[0]) * (static_cast<double>(m[5]) * m[10] - static_cast<double>(m[6]) * m[9]) -
           static_cast<double>(m[1]) * (static_cast<double>(m[4]) * m[10] - static_cast<double>(m[6]) * m[8]) +
           static_cast<double>(m[2]) * (static_cast<double>(m[4]) * m[9] - static_cast<double>(m[5]) * m[8]);
}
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
    const double dx = static_cast<double>(a[3]) - b[3], dy = static_cast<double>(a[7]) - b[7], dz = static_cast<double>(a[11]) - b[11];
    return std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0;
}
static double WorstTerm(const float* a, const float* b)
{
    double w = 0;
    for (int i = 0; i < 12; ++i) { w = std::fmax(w, std::fabs(static_cast<double>(a[i]) - b[i])); }
    return w;
}
static void Axis(float ax, float ay, float az, float deg, float x, float y, float z, float out[12])
{
    const float l = std::sqrt(ax * ax + ay * ay + az * az), r = deg * 0.0174532925f, c = std::cos(r), s = std::sin(r), C = 1.0f - c;
    ax /= l; ay /= l; az /= l;
    const float m[12] = { c + ax * ax * C, ax * ay * C - az * s, ax * az * C + ay * s, x,
                          ay * ax * C + az * s, c + ay * ay * C, ay * az * C - ax * s, y,
                          az * ax * C - ay * s, az * ay * C + ax * s, c + az * az * C, z };
    std::memcpy(out, m, sizeof(m));
}
static void At(const float m[12], float p[3]) { p[0] = m[3]; p[1] = m[7]; p[2] = m[11]; }

static float G[12];      // the gun's mesh frame in the world: x = its left (the sideways axis), y up, z along the barrel
static float Wg[12];     // the reflection on the gun's centre plane
static float N[3];

// ---- the seats of the build 1 guns, in the mesh frame ----
struct Seat { const char* name; float m[12]; };
static Seat g_seat[24];
static int  g_nSeat = 0;
static void AddSeat(const char* name, const float m[12])
{
    g_seat[g_nSeat].name = name;
    std::memcpy(g_seat[g_nSeat].m, m, sizeof(float) * 12);
    ++g_nSeat;
}
static void BuildSeats()
{
    float h[12], t[12], a[12];
    static const float kI[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    reload::DbHingeWorld(reload::kDbSetA, kI, reload::kDbOpenDeg, h);
    for (int s = 0; s < 2; ++s) { wm::Mul34(h, reload::kDbSeat[s], t); AddSeat(s ? "double-barrel R" : "double-barrel L", t); }
    wm::Mul34(h, reload::kDbESeat, t);
    AddSeat("double-barrel e", t);
    reload::DbHingeWorld(reload::kDbSetPe, kI, reload::kDbPeOpenDeg, h);
    wm::Mul34(h, reload::kDbPeSeat, t);
    AddSeat("single-shot", t);
    static const char* const kSch[6] = { "schofield 0", "schofield 1", "schofield 2", "schofield 3", "schofield 4", "schofield 5" };
    for (int j = 0; j < 6; ++j) {
        const float tr[12] = { 1, 0, 0, reload::kSchChamberDelta[j][0], 0, 1, 0, reload::kSchChamberDelta[j][1], 0, 0, 1,
                               reload::kSchChamberDelta[j][2] };
        reload::DbMeshHingeG(reload::kDbGeomSch, reload::kSchOpenDeg, h);
        wm::Mul34(h, tr, a);
        wm::Mul34(a, reload::kSchLoad[reload::kSchLoadFrames - 1].shellM[0], t);
        AddSeat(kSch[j], t);
    }
    // a magazine's seat in the gun's plane, tilted as a pistol's, and one 4 mm beside it (the most a build 1 gun may be off)
    Axis(1, 0, 0, 17.0f, 0.0f, -0.04f, 0.03f, t);
    AddSeat("magazine", t);
    Axis(1, 0, 0, -12.0f, 0.004f, -0.02f, 0.07f, t);
    AddSeat("magazine 4 mm off", t);
}

static void SeatExact()
{
    double worst = 0, worstDet = 0;
    for (int i = 0; i < g_nSeat; ++i) {
        float m[12], p[3], W[12], S[12], d[12];
        wm::Mul34(G, g_seat[i].m, m);
        At(m, p);
        rflip::PlaneThrough(N, p, W);
        CHECK(rflip::PartFlip(m, N, p, S));
        rflip::HeldDraw(W, m, S, d);
        worst = std::fmax(worst, WorstTerm(d, m));
        worstDet = std::fmax(worstDet, std::fabs(Det(d) - 1.0));
    }
    std::printf("SeatExact: %d seats, worst term %.2e, worst det error %.2e\n", g_nSeat, worst, worstDet);
    CHECK(worst <= 1e-5);
    CHECK(worstDet <= 1e-4);
}

static void RailExact()
{
    double worst = 0;
    for (int i = 0; i < g_nSeat; ++i) {
        float m[12], p[3], W[12], S[12], d[12];
        wm::Mul34(G, g_seat[i].m, m);
        At(m, p);
        rflip::PlaneThrough(N, p, W);
        CHECK(rflip::PartFlip(m, N, p, S));
        // 30 mm along an axis of the gun's plane: down and back
        for (int r = 0; r < 3; ++r) { m[4 * r + 3] += 0.03f * (-0.8f * G[4 * r + 1] - 0.6f * G[4 * r + 2]); }
        rflip::HeldDraw(W, m, S, d);
        worst = std::fmax(worst, WorstTerm(d, m));
    }
    std::printf("RailExact: worst term %.2e\n", worst);
    CHECK(worst <= 1e-5);
}

// the real right hand k, and the virtual left one a plane makes of it
static void RightHand(int k, float R[12])
{
    const float f = static_cast<float>(k);
    Axis(0.3f + 0.1f * f, 1.0f - 0.07f * f, 0.5f, 17.0f * f - 200.0f, 1.0f + 0.02f * f, 1.3f - 0.01f * f, -0.4f + 0.015f * f, R);
}

static void ProperInTheHand()
{
    double worst = 0, plain = 0;
    float rel[12], S[12], seat[12], p[3];
    Axis(0.2f, 0.4f, 0.9f, 71.0f, -0.05f, 0.02f, 0.03f, rel);
    wm::Mul34(G, g_seat[0].m, seat);
    At(seat, p);
    CHECK(rflip::PartFlip(seat, N, p, S));
    for (int k = 0; k < 50; ++k) {
        float R[12], L[12], M[12], d[12], t[12];
        RightHand(k, R);
        thm::ToLeft34(Wg, R, kWmHandC, L);
        wm::Mul34(L, rel, M);
        rflip::HeldDraw(Wg, M, S, d);
        worst = std::fmax(worst, std::fabs(Det(d) - 1.0));
        wm::Mul34(Wg, M, t);   // CONTROL: the plain mirror turns the mesh inside out
        plain = std::fmax(plain, std::fabs(Det(t) + 1.0));
    }
    std::printf("Proper: 50 hands, worst det error %.2e | plain mirror det is -1 within %.2e\n", worst, plain);
    CHECK(worst <= 1e-4);
    CHECK(plain <= 1e-4);
}

static void CentrePlaneMisses()
{
    float m[12], p[3], S[12], d[12];
    wm::Mul34(G, g_seat[0].m, m);
    At(m, p);
    CHECK(rflip::PartFlip(m, N, p, S));
    rflip::HeldDraw(Wg, m, S, d);
    const double off = DistMm(d, m);
    std::printf("CentrePlaneMisses (control): a double-barrel's left chamber %.1f mm off with the gun's centre plane\n", off);
    CHECK(off > 20.0 && off < 26.0);
}

static void HandFollowsRealHand()
{
    double worst = 0;
    float rel[12], S[12], seat[12], p[3];
    Axis(0.2f, 0.4f, 0.9f, 71.0f, -0.05f, 0.02f, 0.03f, rel);
    wm::Mul34(G, g_seat[2].m, seat);
    At(seat, p);
    CHECK(rflip::PartFlip(seat, N, p, S));
    const float p2[3] = { G[3] + 0.0129f * G[0], G[7] + 0.0129f * G[4], G[11] + 0.0129f * G[8] };
    float W2[12];
    rflip::PlaneThrough(N, p2, W2);
    for (int k = 0; k < 50; ++k) {
        float R[12], iR[12], in[2][12];
        RightHand(k, R);
        wm::InvOrtho34(R, iR);
        for (int w = 0; w < 2; ++w) {
            const float* W = w ? W2 : Wg;
            float L[12], M[12], d[12];
            thm::ToLeft34(W, R, kWmHandC, L);
            wm::Mul34(L, rel, M);
            rflip::HeldDraw(W, M, S, d);
            wm::Mul34(iR, d, in[w]);
        }
        worst = std::fmax(worst, WorstTerm(in[0], in[1]));
        if (k > 0) { continue; }
        // and it is where the left hand would have it, flipped: hand -> part translation = the mirror of rel's
        float want[3];
        const float t[3] = { rel[3], rel[7], rel[11] };
        thm::PalmToRight(t, want);
        const float a[12] = { 0, 0, 0, in[0][3], 0, 0, 0, in[0][7], 0, 0, 0, in[0][11] };
        const float b[12] = { 0, 0, 0, want[0], 0, 0, 0, want[1], 0, 0, 0, want[2] };
        CHECK(DistMm(a, b) <= 0.1);
    }
    std::printf("HandFollowsRealHand: two planes, worst term %.2e\n", worst);
    CHECK(worst <= 1e-5);
}

static double g_lockMm = 0, g_lockDeg = 0, g_wrongMin = 1e9;
static int g_lockRows = 0;
static void LockOne(const float L[12])
{
    float p[3], W[12], R[12], back[12], Wu[12], Ru[12];
    At(G, p);
    rflip::PlaneThrough(N, p, W);
    thm::Hand34(W, L, kWmHandC, R);
    CHECK(std::fabs(Det(R) - 1.0) <= 1e-4);   // a real right hand, not a left one inside out
    thm::ToLeft34(W, R, kWmHandC, back);
    g_lockMm = std::fmax(g_lockMm, DistMm(back, L));
    g_lockDeg = std::fmax(g_lockDeg, AngDeg(back, L));
    const float up[3] = { G[1], G[5], G[9] };   // CONTROL: the gun's up axis as the mirror's normal
    rflip::PlaneThrough(up, p, Wu);
    thm::Hand34(Wu, L, kWmHandC, Ru);
    g_wrongMin = std::fmin(g_wrongMin, std::fmax(DistMm(Ru, R) / 10.0, AngDeg(Ru, R) / 10.0));
    ++g_lockRows;
}
static void LockMirrors()
{
    float part[12], t[12];
    Axis(0.9f, 0.1f, 0.2f, 33.0f, 0.0f, 0.05f, 0.1f, t);
    wm::Mul34(G, t, part);
    const reload::HandRow* const sets[3] = { reload::kRackRows, reload::kMagRows, reload::kPullRows };
    const int n[3] = { reload::kRackRowsCount, reload::kMagRowsCount, reload::kPullRowsCount };
    for (int s = 0; s < 3; ++s) {
        for (int i = 0; i < n[s]; ++i) {
            float pos[3], r9[9];
            CHECK(reload::LockedHand(part, sets[s][i], pos, r9));
            const float L[12] = { r9[0], r9[1], r9[2], pos[0], r9[3], r9[4], r9[5], pos[1], r9[6], r9[7], r9[8], pos[2] };
            LockOne(L);
        }
    }
    for (const reload::PumpLockRow& r : reload::kPumpLockRows) {
        const float h[12] = { r.handR[0], r.handR[1], r.handR[2], r.handT[0], r.handR[3], r.handR[4], r.handR[5], r.handT[1],
                              r.handR[6], r.handR[7], r.handR[8], r.handT[2] };
        float L[12];
        wm::Mul34(G, h, L);
        LockOne(L);
    }
    static const reload::DbAnim kA[] = { reload::DbAnim::Open, reload::DbAnim::Pull, reload::DbAnim::Load, reload::DbAnim::PullE,
                                         reload::DbAnim::LoadE, reload::DbAnim::OpenPe, reload::DbAnim::PullPe, reload::DbAnim::LoadPe,
                                         reload::DbAnim::LoadSch, reload::DbAnim::LoadSix, reload::DbAnim::LoadWalker };
    for (reload::DbAnim a : kA) {
        for (int k = 1; k <= reload::DbAnimFrames(a); ++k) {
            float L[12];
            wm::Mul34(G, reload::DbFrameAt(a, k).hand, L);
            LockOne(L);
        }
    }
    std::printf("LockMirrors: %d hands, worst %.4f mm / %.4f deg | wrong axis (control) misses by at least %.1f x the bar\n", g_lockRows,
                g_lockMm, g_lockDeg, g_wrongMin);
    CHECK(g_lockMm <= 0.1);
    CHECK(g_lockDeg <= 0.01);
    CHECK(g_wrongMin > 1.0);
}

static void NormalAndPlane()
{
    float n[3];
    CHECK(rflip::Normal(Wg, n));
    CHECK(std::fabs(std::fabs(n[0] * G[0] + n[1] * G[4] + n[2] * G[8]) - 1.0f) <= 1e-5f);
    static const float kId[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    CHECK(!rflip::Normal(kId, n));   // no reflection, no normal
    // a plane through p keeps p, and is its own inverse
    const float p[3] = { 0.3f, -1.1f, 0.7f };
    float W[12], q[3], WW[12];
    rflip::PlaneThrough(N, p, W);
    thm::Point(W, p, q);
    for (int i = 0; i < 3; ++i) { CHECK(std::fabs(q[i] - p[i]) <= 1e-5f); }
    wm::Mul34(W, W, WW);
    CHECK(WorstTerm(WW, kId) <= 1e-5);
    const float flat[12] = { 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    float S[12];
    CHECK(!rflip::PartFlip(flat, N, p, S));
}

static void ScaledSeat()
{
    // a game world may carry scale: the flip of a part is the same
    float m[12], p[3], S1[12], S2[12];
    wm::Mul34(G, g_seat[1].m, m);
    At(m, p);
    CHECK(rflip::PartFlip(m, N, p, S1));
    for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) { m[4 * r + c] *= 1.07f; } }
    CHECK(rflip::PartFlip(m, N, p, S2));
    CHECK(WorstTerm(S1, S2) <= 1e-5);
}

static void OffCentreBone()
{
    // the toy gun's can: its bone hangs 14 mm to the gun's right of the can's middle, the can itself is on the gun's centre plane. The lane is
    // the centre plane: the seat still comes back exactly, and the can's middle does not move in the hand.
    float b[12], m[12], S[12], d[12], T[12];
    Axis(0.3f, 0.2f, 0.93f, -95.0f, -0.014f, 0.0575f, 0.2512f, b);
    wm::Mul34(G, b, m);
    const float p[3] = { G[3], G[7], G[11] };
    CHECK(rflip::PartFlip(m, N, p, S));
    rflip::HeldDraw(Wg, m, S, d);
    CHECK(WorstTerm(d, m) <= 1e-5);
    // the middle, in the bone's frame: the mesh point (0, 0.0575, 0.2512)
    const float mid[3] = { 0.0f, 0.0575f, 0.2512f };
    float iv[12], q[3], o[3];
    wm::InvOrtho34(b, iv);
    thm::Point(iv, mid, q);
    thm::Point(S, q, o);
    for (int i = 0; i < 3; ++i) { CHECK(std::fabs(o[i] - q[i]) <= 1e-5f); }
    // CONTROL: the flip through the bone itself throws the middle 28 mm
    const float pb[3] = { m[3], m[7], m[11] };
    CHECK(rflip::PartFlip(m, N, pb, T));
    thm::Point(T, q, o);
    const float e = std::sqrt((o[0] - q[0]) * (o[0] - q[0]) + (o[1] - q[1]) * (o[1] - q[1]) + (o[2] - q[2]) * (o[2] - q[2]));
    std::printf("OffCentreBone: the bone's own plane (control) throws the can's middle %.1f mm\n", e * 1000.0f);
    CHECK(e > 0.027f && e < 0.029f);
}

static void StrokeKept()
{
    const float back[3] = { -G[2], -G[6], -G[10] }, side[3] = { G[0], G[4], G[8] };
    float o[3];
    rflip::Dir(N, back, o);
    for (int i = 0; i < 3; ++i) { CHECK(std::fabs(o[i] - back[i]) <= 1e-5f); }
    rflip::Dir(N, side, o);
    for (int i = 0; i < 3; ++i) { CHECK(std::fabs(o[i] + side[i]) <= 1e-5f); }
}

static void RightReloadsGuns()
{
    CHECK(rflip::RightReloads(Family::Pistol, "wn_pistol_b"));
    CHECK(rflip::RightReloads(Family::Pistol, "wn_pistol_harraneagle"));
    CHECK(rflip::RightReloads(Family::Pistol, "wn_shisha_gun"));
    CHECK(rflip::RightReloads(Family::Pistol, nullptr));   // a pistol with no table row
    CHECK(rflip::RightReloads(Family::DBarrel, "wn_shotgun_a"));
    CHECK(rflip::RightReloads(Family::DBarrel, "wn_pistol_e"));
    CHECK(rflip::RightReloads(Family::Break6, "wn_schofield"));
    CHECK(rflip::RightReloads(Family::Pump, "wn_shotgun_b"));
    CHECK(rflip::RightReloads(Family::Pump, "wn_shotgun_c"));
    CHECK(rflip::RightReloads(Family::Smg, "wn_submachine_d"));
    CHECK(rflip::RightReloads(Family::Rifle, "wn_rifle_d"));
    CHECK(rflip::RightReloads(Family::Rifle, "wn_rifle_comando"));
    static const char* const kRifles[] = { "wn_rifle_a", "wn_rifle_b", "wn_rifle_b_reddot", "wn_rifle_c", "wn_rifle_retrowave", "wn_rifle_rust",
                                           "wn_grenadelauncher_a" };
    for (const char* m : kRifles) {   // build 2: accepted, and each handle off the centre has a right-hand row (the launcher has no handle)
        CHECK(rflip::RightReloads(Family::Rifle, m));
        CHECK(rflip::NeedsRightRow(Family::Rifle, m) == (std::strcmp(m, "wn_grenadelauncher_a") != 0));
        CHECK((reload::RackRowRightFor(m) != nullptr) == rflip::NeedsRightRow(Family::Rifle, m));
    }
    static const char* const kSmgs[] = { "wn_submachine_a", "wn_submachine_b", "wn_submachine_rust", "wn_smg_harraneagle" };
    for (const char* m : kSmgs) {
        CHECK(rflip::RightReloads(Family::Smg, m) && rflip::NeedsRightRow(Family::Smg, m));
        CHECK(reload::RackRowRightFor(m) != nullptr);
    }
    static const char* const kCentre[] = { "wn_submachine_d", "wn_rifle_d", "wn_rifle_comando", "wn_rifle_a+r" };   // no row of their own
    for (const char* m : kCentre) { CHECK(reload::RackRowRightFor(m) == nullptr); }
    CHECK(!rflip::NeedsRightRow(Family::Smg, "wn_submachine_d") && !rflip::NeedsRightRow(Family::Rifle, "wn_rifle_comando"));
    CHECK(reload::RackRowRightFor(nullptr) == nullptr && !rflip::NeedsRightRow(Family::Rifle, nullptr));
    CHECK(!rflip::RightReloads(Family::Rifle, nullptr));
    CHECK(!rflip::RightReloads(Family::Smg, nullptr));
    CHECK(rflip::RightReloads(Family::Gate, "wn_revolver_walker"));
    CHECK(rflip::RightReloads(Family::Fuel, "wn_chainsaw_a"));
    CHECK(!rflip::RightReloads(Family::Crossbow, "wn_crossbow_f"));
    CHECK(!rflip::RightReloads(Family::None, "wn_pistol_b"));
}

static void GripHandChange()
{
    rflip::GripLatch g;
    CHECK(rflip::GripStep(g, false, true));      // no change of hand: the answer is the grip
    CHECK(!rflip::GripStep(g, false, false));
    CHECK(rflip::GripStep(g, false, true));
    CHECK(!rflip::GripStep(g, true, true));      // the right hand's turn, its grip already squeezed
    CHECK(!rflip::GripStep(g, true, true));
    CHECK(!rflip::GripStep(g, true, false));     // let go
    CHECK(rflip::GripStep(g, true, true));       // a press of its own
    CHECK(!rflip::GripStep(g, false, true));     // and back
    CHECK(!rflip::GripStep(g, false, false));
    CHECK(rflip::GripStep(g, false, true));
    rflip::GripLatch h;
    CHECK(!rflip::GripStep(h, true, false));     // a change with the grip open costs nothing: the next press counts
    CHECK(rflip::GripStep(h, true, true));
}

// a lane is kept as its distance from the gun's centre plane, so it stays right while the gun moves: latched on one gun pose, used on another
static void LaneMovesWithTheGun()
{
    float c[3], W[12], Wp[12], G2[12], p[3], p2[3];
    At(G, c);
    rflip::LaneW(N, c, 0.0f, W);
    CHECK(WorstTerm(W, Wg) <= 1e-5);   // no offset = the centre plane
    const float local[3] = { -0.0116f, 0.036f, -0.0734f };   // the double-barrel's right chamber
    thm::Point(G, local, p);
    const float off = rflip::LaneOf(N, c, p);
    CHECK(std::fabs(off + 0.0116f) <= 1e-5f);
    Axis(-0.2f, 0.9f, 0.3f, -77.0f, -4.0f, 0.2f, 1.7f, G2);   // the gun somewhere else
    const float n2[3] = { G2[0], G2[4], G2[8] };
    At(G2, c);
    thm::Point(G2, local, p2);
    rflip::PlaneThrough(n2, p2, Wp);
    rflip::LaneW(n2, c, off, W);
    CHECK(WorstTerm(W, Wp) <= 1e-5);
}

// the lock's answer for the right arm: the approved left hand mirrored, and the way back gives the left one again
static void LockForTheRight()
{
    double worst = 0, deg = 0;
    for (int k = 0; k < 24; ++k) {
        float L[12], Lb[12], pos[3], r9[9], pr[3], rr[9];
        RightHand(k, L);   // any hand pose
        At(L, pos);
        for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) { r9[3 * r + c] = L[4 * r + c]; } }
        rflip::LockedRight(Wg, pos, r9, pr, rr);
        const float R34[12] = { rr[0], rr[1], rr[2], pr[0], rr[3], rr[4], rr[5], pr[1], rr[6], rr[7], rr[8], pr[2] };
        CHECK(std::fabs(Det(R34) - 1.0) <= 1e-4);   // a hand, not its mirror image
        thm::ToLeft34(Wg, R34, kWmHandC, Lb);
        worst = std::fmax(worst, DistMm(L, Lb));
        deg = std::fmax(deg, AngDeg(L, Lb));
    }
    std::printf("LockForTheRight: back to the left hand within %.4f mm / %.4f deg\n", worst, deg);
    CHECK(worst <= 0.1);
    CHECK(deg <= 0.1);
}

// the double-barrel's spent shells: the hand mirrors on the gun's centre, so each shell follows the other one's track and leaves its OWN
// chamber. Control: on its own track it would leave the other chamber.
static void SpentShellLeavesItsChamber()
{
    static const float kI[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    float h[12];
    reload::DbHingeWorld(reload::kDbSetA, kI, reload::kDbOpenDeg, h);
    float seat[2][12];
    for (int s = 0; s < 2; ++s) {
        float t[12];
        wm::Mul34(h, reload::kDbSeat[s], t);
        wm::Mul34(G, t, seat[s]);
    }
    for (int s = 0; s < 2; ++s) {
        const int t = rflip::PullTrack(s, true);
        CHECK(t == 1 - s);
        CHECK(rflip::PullTrack(s, false) == s);   // one chamber: its own
        float S[12], d[12], own[12], p[3];
        At(seat[t], p);
        CHECK(rflip::PartFlip(seat[t], N, p, S));
        rflip::HeldDraw(Wg, seat[t], S, d);
        CHECK(DistMm(d, seat[s]) <= 0.2);
        CHECK(AngDeg(d, seat[s]) <= 0.1);
        At(seat[s], p);
        CHECK(rflip::PartFlip(seat[s], N, p, S));
        rflip::HeldDraw(Wg, seat[s], S, own);
        CHECK(DistMm(own, seat[s]) > 20.0);
    }
}

// a press the reload owned keeps its button withheld after the hand stops reloading, until it opens
static void OwnedPressStaysWithheld()
{
    bool keep = false;
    CHECK(!rflip::KeepStep(keep, false, true, true));    // nothing owned
    CHECK(!rflip::KeepStep(keep, true, true, true));     // owned and still the reloading hand: the reload withholds it itself
    CHECK(rflip::KeepStep(keep, true, false, true));     // the hand stopped reloading with the grip down
    CHECK(rflip::KeepStep(keep, false, false, true));
    CHECK(!rflip::KeepStep(keep, false, false, false));  // let go
    CHECK(!rflip::KeepStep(keep, false, false, true));   // the next press is the game's
    CHECK(!rflip::KeepStep(keep, true, false, false));   // owned, but already open
}

int main()
{
    Axis(0.37f, -0.81f, 0.45f, 118.0f, 2.1f, 1.4f, -3.3f, G);
    CHECK(thm::Plane(G, 0, Wg));
    N[0] = G[0]; N[1] = G[4]; N[2] = G[8];
    BuildSeats();
    NormalAndPlane();
    SeatExact();
    RailExact();
    ProperInTheHand();
    CentrePlaneMisses();
    HandFollowsRealHand();
    LockMirrors();
    ScaledSeat();
    OffCentreBone();
    StrokeKept();
    RightReloadsGuns();
    GripHandChange();
    LaneMovesWithTheGun();
    LockForTheRight();
    SpentShellLeavesItsChamber();
    OwnedPressStaysWithheld();
    std::printf("reload_flip_test: %d failure(s)\n", g_fail);
    return g_fail;
}
