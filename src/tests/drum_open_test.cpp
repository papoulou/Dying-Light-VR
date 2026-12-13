// drum_open_test - the grenade launcher's drum: out and in anywhere in the half circle left - up - right, grabbed all the way round
// (trace docs/traces/20261213_1530_f5b3b2_side_part_guns.md). Jay 2026-12-13: "you should be able to pull the mag out in a 180' half circle from its standing
// point in the launcher itself" + "we can increase the grab size".
#include "drum_open.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "magrail_logic.h"
#include "reload_flip.h"

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace dlvr;
using namespace dlvr::reload;

static void Mul(const float A[12], const float B[12], float o[12]) { wm::Mul34(A, B, o); }
static float Dist(const float a[3], const float b[3])
{
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// the launcher's bone_root and bone_clip rests (OUR mesh wn_grenadelauncher_a_hq), and a gun held at a skew angle somewhere in the world
static const float kRoot[12] = { -0.000425f, 0.959903f, 0.280333f, 0.0f, 0, 0, 0, 0, 0, 0, 0, 0 };

int main()
{
    // a gun pose: a rotation about a skew axis + a place
    const float ax[3] = { 0.36f, 0.48f, 0.8f };
    const float an = 0.9f, c = std::cos(an), s = std::sin(an), C = 1 - c;
    const float G[12] = { c + ax[0] * ax[0] * C, ax[0] * ax[1] * C - ax[2] * s, ax[0] * ax[2] * C + ax[1] * s, 1.3f,
                          ax[1] * ax[0] * C + ax[2] * s, c + ax[1] * ax[1] * C, ax[1] * ax[2] * C - ax[0] * s, 1.5f,
                          ax[2] * ax[0] * C - ax[1] * s, ax[2] * ax[1] * C + ax[0] * s, c + ax[2] * ax[2] * C, -0.7f };
    // bone_root's rest in the mesh frame: its columns are the parent-frame axes' inverses - built from the header's own constants
    float R[12];
    for (int k = 0; k < 3; ++k) {
        R[k] = drum::kLeft[k];
        R[4 + k] = drum::kUp[k];
        R[8 + k] = drum::kFwd[k];
    }
    R[3] = 0.0064f; R[7] = -0.0405f; R[11] = -0.0416f;
    (void)kRoot;
    float pw[12];
    Mul(G, R, pw);
    float L[3], U[3], F[3];
    CHECK(drum::Frame(pw, L, U, F));
    for (int r = 0; r < 3; ++r) {   // the gun's own left / up / forward
        CHECK(std::fabs(L[r] - G[4 * r]) < 2e-3f);
        CHECK(std::fabs(U[r] - G[4 * r + 1]) < 2e-3f);
        CHECK(std::fabs(F[r] - G[4 * r + 2]) < 2e-3f);
    }
    CHECK(std::fabs(L[0] * U[0] + L[1] * U[1] + L[2] * U[2]) < 1e-3f);

    // OutAnyWay: the hand 0.1 m out at 0 / 45 / 90 / 135 / 180 deg - the drum is where the hand is
    for (int deg = 0; deg <= 180; deg += 45) {
        const float a = static_cast<float>(deg) * 3.14159265f / 180.0f;
        float v[3];
        for (int r = 0; r < 3; ++r) { v[r] = 0.1f * (std::cos(a) * L[r] + std::sin(a) * U[r]); }
        float pa, pb, dir[3];
        drum::InOpening(v, L, U, &pa, &pb);
        const float t = drum::Out(pa, pb, L, U, dir);
        CHECK(std::fabs(t - 0.1f) < 2e-4f);
        for (int r = 0; r < 3; ++r) { CHECK(std::fabs(dir[r] * t - v[r]) < 3e-4f); }
        // the rail with that direction: on the line until the clear distance, easing past it, free after
        rail::Params p;
        p.clearM = 0.1281f;
        p.easeM = 0.03f;
        rail::State st;
        st.onRail = true;
        CHECK(rail::Decide(st, t, 0.0f, 0.0f, p) == rail::Kind::Rail);
        CHECK(rail::Decide(st, 0.14f, 0.0f, 0.0f, p) == rail::Kind::Ease);
        CHECK(rail::Decide(st, 0.16f, 0.0f, 0.0f, p) == rail::Kind::Free);
    }
    // BlockedWays: straight down and along the barrel move nothing ; down and left keeps only the left part
    {
        float v[3], pa, pb, dir[3];
        for (int r = 0; r < 3; ++r) { v[r] = -0.1f * U[r]; }
        drum::InOpening(v, L, U, &pa, &pb);
        CHECK(drum::Out(pa, pb, L, U, dir) < 1e-3f);
        for (int r = 0; r < 3; ++r) { v[r] = 0.1f * F[r]; }
        drum::InOpening(v, L, U, &pa, &pb);
        CHECK(drum::Out(pa, pb, L, U, dir) < 2e-3f);
        for (int r = 0; r < 3; ++r) { v[r] = 0.06f * L[r] - 0.08f * U[r]; }
        drum::InOpening(v, L, U, &pa, &pb);
        const float t = drum::Out(pa, pb, L, U, dir);
        CHECK(std::fabs(t - 0.06f) < 1e-3f);
        CHECK(std::fabs(dir[0] - L[0]) + std::fabs(dir[1] - L[1]) + std::fabs(dir[2] - L[2]) < 1e-2f);
    }
    // InAnyWay: the part of a free drum's place that lies outside the opening (along the barrel, below) is its lateral distance
    {
        float v[3], pa, pb;
        for (int r = 0; r < 3; ++r) { v[r] = 0.09f * U[r] + 0.02f * F[r]; }
        CHECK(std::fabs(drum::InOpening(v, L, U, &pa, &pb) - 0.02f) < 1e-3f);
        for (int r = 0; r < 3; ++r) { v[r] = 0.09f * L[r] - 0.05f * U[r]; }
        CHECK(std::fabs(drum::InOpening(v, L, U, &pa, &pb) - 0.05f) < 1e-3f);
    }
    // GrabAllRound: the new zone holds the old ball (0.12 m round Jay's dot, on the drum's left face) ; the front two-hand grip is outside it
    {
        const float mid[3] = { 0.0f, 0.1482f, 0.0903f }, fwd[3] = { 0, 0, 1 }, dot[3] = { 0.054f, 0.142f, 0.041f }, grip[3] = { 0.0109f, 0.0797f, 0.3171f };
        const float zone = 0.08f + reload::kGrabWidenM;
        CHECK(drum::ToSurface(mid, mid, fwd) == 0.0f);
        CHECK(drum::ToSurface(dot, mid, fwd) < 0.004f);
        float worst = 0.0f;
        for (int i = 0; i < 400; ++i) {   // points on the old ball's skin
            const float u = std::acos(1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / 400.0f), w = 2.399963f * static_cast<float>(i);
            const float q[3] = { dot[0] + zone * std::sin(u) * std::cos(w), dot[1] + zone * std::sin(u) * std::sin(w), dot[2] + zone * std::cos(u) };
            worst = std::fmax(worst, drum::GrabDist(q, mid, fwd));
        }
        std::printf("the old ball's farthest point reads %.1f mm (zone %.0f mm)\n", worst * 1000.0f, zone * 1000.0f);
        CHECK(worst <= zone);
        const float d = drum::GrabDist(grip, mid, fwd);
        std::printf("the front grip is %.0f mm from the drum\n", d * 1000.0f);
        CHECK(d > zone + 0.04f);
        const float right[3] = { -0.15f, 0.1482f, 0.0903f }, top[3] = { 0.0f, 0.30f, 0.0903f };   // reachable from the right and from above now
        CHECK(drum::ToSurface(right, mid, fwd) <= zone && drum::ToSurface(top, mid, fwd) <= zone);
        CHECK(Dist(right, dot) > zone && Dist(top, dot) > zone);                                  // control: the old ball reached neither
    }
    // MirrorSame: a drum held by the RIGHT hand (drawn W x M x S) goes out to the right by as much as the virtual one goes left
    {
        const float n[3] = { G[0], G[4], G[8] }, cc[3] = { G[3], G[7], G[11] };
        float W[12];
        rflip::PlaneThrough(n, cc, W);
        float v[3], pa, pb, dir[3], m[3], ma, mb;
        for (int r = 0; r < 3; ++r) { v[r] = 0.07f * L[r] + 0.05f * U[r]; }
        drum::InOpening(v, L, U, &pa, &pb);
        drum::Out(pa, pb, L, U, dir);
        rflip::Dir(n, v, m);
        drum::InOpening(m, L, U, &ma, &mb);
        CHECK(std::fabs(ma + pa) < 1e-3f && std::fabs(mb - pb) < 1e-3f);
    }
    // InAtAnyTurn (Jay after RUN LR12: "it'll only register on the left side"): a drum held turned any way about the barrel line, tilted a little, 90 mm out at any side of
    // the opening, is in line. CONTROL: measured at the bone (342 mm from the drum) the same drum is far outside the 50 mm capture.
    {
        float Cl[12];   // bone_clip's rest: its columns are the gun's axes seen from the bone (drum_open.h), the middle at (0, 0.14815, 0.09026)
        for (int k = 0; k < 3; ++k) { Cl[k] = drum::kLeftMag[k]; Cl[4 + k] = drum::kUpMag[k]; Cl[8 + k] = drum::kFwdMag[k]; }
        const float mm[3] = { 0.0f, 0.14815f, 0.09026f };
        for (int r = 0; r < 3; ++r) { Cl[4 * r + 3] = mm[r] - (Cl[4 * r] * drum::kMid[0] + Cl[4 * r + 1] * drum::kMid[1] + Cl[4 * r + 2] * drum::kMid[2]); }
        for (int r = 0; r < 3; ++r) { for (int k = 0; k < 3; ++k) { Cl[4 * r + k] *= 1.3f; } }   // the game may draw the part with scale
        for (int r = 0; r < 3; ++r) { Cl[4 * r + 3] = mm[r] - (Cl[4 * r] * drum::kMid[0] + Cl[4 * r + 1] * drum::kMid[1] + Cl[4 * r + 2] * drum::kMid[2]); }
        float seat[12], m0[3];
        Mul(G, Cl, seat);
        drum::Middle(seat, m0);
        float worstLat = 0.0f, worstTilt = 0.0f, worstRoll = 0.0f, oldBest = 1e9f;
        for (int side = 0; side <= 180; side += 45) {
            for (int turn = -175; turn <= 180; turn += 25) {
                // turned about the barrel line through the middle, then tipped 20 deg about the gun's up, then moved 90 mm out
                const float a = static_cast<float>(turn) * 3.14159265f / 180.0f, t = 20.0f * 3.14159265f / 180.0f;
                float held[12], q[12];
                drum::Turned(seat, F, m0, a, q);
                drum::Turned(q, U, m0, t, held);
                const float b = static_cast<float>(side) * 3.14159265f / 180.0f;
                for (int r = 0; r < 3; ++r) { held[4 * r + 3] += 0.09f * (std::cos(b) * L[r] + std::sin(b) * U[r]); }
                float m1[3], v[3], pa, pb, dir[3];
                drum::Middle(held, m1);
                for (int r = 0; r < 3; ++r) { v[r] = m1[r] - m0[r]; }
                worstLat = std::fmax(worstLat, drum::InOpening(v, L, U, &pa, &pb));
                CHECK(std::fabs(drum::Out(pa, pb, L, U, dir) - 0.09f) < 1e-3f);
                worstTilt = std::fmax(worstTilt, std::fabs(drum::TiltDeg(seat, held) - 20.0f));
                // the nearest of the six turns: what is left to turn on the way in is at most half a step (+ the tip)
                const int k = drum::NearestTurn(seat, held);
                float in[12], m2[3];
                drum::SeatTurned(seat, k, in);
                drum::Middle(in, m2);
                CHECK(Dist(m2, m0) < 1e-5f && drum::TiltDeg(seat, in) < 0.05f);
                float s0, l0, ang;
                rail::Measure(in, dir, held, &s0, &l0, &ang);
                worstRoll = std::fmax(worstRoll, ang);
                if (turn > 20 || turn < -20) {   // CONTROL: the old measure, at the bone
                    const float w[3] = { held[3] - seat[3], held[7] - seat[7], held[11] - seat[11] };
                    oldBest = std::fmin(oldBest, drum::InOpening(w, L, U, &pa, &pb) + std::fabs(rail::detail::Len3(w[0], w[1], w[2]) - 0.09f));
                }
            }
        }
        std::printf("InAtAnyTurn: lateral at most %.2f mm, tilt read within %.2f deg, left to turn at most %.0f deg | control, at the bone: %.0f mm off at best\n",
                    worstLat * 1000.0f, worstTilt, worstRoll, oldBest * 1000.0f);
        CHECK(worstLat < 1e-3f);
        CHECK(worstTilt < 0.1f);
        CHECK(worstRoll < 38.0f);
        CHECK(oldBest > 0.05f);
        // six steps make the same seat ; a drum held back to front is refused by the tilt
        float six[12], back[12];
        drum::SeatTurned(seat, 6, six);
        for (int i = 0; i < 12; ++i) { CHECK(std::fabs(six[i] - seat[i]) < 1e-4f); }
        drum::Turned(seat, U, m0, 3.14159265f, back);
        CHECK(drum::TiltDeg(seat, back) > 179.0f);
        // AboutTheMiddle: there and back, with the part's scale
        float am[12], bk[12];
        drum::AtMiddle(seat, am);
        CHECK(std::fabs(am[3] - m0[0]) < 1e-6f && std::fabs(am[7] - m0[1]) < 1e-6f && std::fabs(am[11] - m0[2]) < 1e-6f);
        drum::FromMiddle(am, bk);
        for (int i = 0; i < 12; ++i) { CHECK(std::fabs(bk[i] - seat[i]) < 1e-5f); }
    }
    std::printf("drum_open_test: %d failure(s)\n", g_fail);
    return g_fail ? 1 : 0;
}
