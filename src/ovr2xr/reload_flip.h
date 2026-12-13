// F5b stage 3 (plan docs/superpowers/plans/2026-12-12-f5b-stage3-build1-left-reload-holsters.md Task 1, trace
// docs/traces/20261212_1100_f5b3_flip_math.md): the manual reload of a gun wielded LEFT, done by the RIGHT hand - pure. The right hand is
// mirrored to a virtual left one on a plane parallel to the gun's centre plane (twohand_mirror.h), the reload runs as it is, and what that
// virtual hand HOLDS is drawn W x M x S: W the same reflection, S the part's own, so the mesh is right side out. With S taken from the
// same plane at the part's seat, W x seat x S = seat - a seated part, and one on the well's line, stays exactly where the gun has it.
// Every matrix is 3x4 row-major. Checked by src_beta/src/tests/reload_flip_test.cpp.
#pragma once

#include <cmath>

#include "reload_guns.h"
#include "twohand_mirror.h"

namespace dlvr {
namespace rflip {

// the unit normal of a reflection built by thm::Plane / PlaneThrough (its sign is free). False if W is no reflection.
inline bool Normal(const float W[12], float n[3])
{
    // I - W = 2 n n^T: its largest diagonal names the best column
    int k = 0;
    for (int i = 1; i < 3; ++i) { if (W[5 * i] < W[5 * k]) { k = i; } }
    const float d = 1.0f - W[5 * k];
    if (!(d > 1e-3f)) { return false; }
    const float s = 1.0f / std::sqrt(2.0f * d);
    for (int r = 0; r < 3; ++r) { n[r] = ((r == k ? 1.0f : 0.0f) - W[4 * r + k]) * s; }
    return true;
}

// the reflection on the plane with unit normal n through p
inline void PlaneThrough(const float n[3], const float p[3], float W[12])
{
    const float d = n[0] * p[0] + n[1] * p[1] + n[2] * p[2];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { W[4 * r + c] = (r == c ? 1.0f : 0.0f) - 2.0f * n[r] * n[c]; }
        W[4 * r + 3] = 2.0f * n[r] * d;
    }
}

// the part's own reflection: the world reflection on the plane (n, p) as the part sees it where it SITS on the gun. seat34 = that pose (never
// where the hand has it now), so S is a constant of the part, and PlaneThrough(n, p) x seat x S = seat. p = a point of the plane the part is
// symmetrical about: the gun's centre plane for a magazine (the toy gun's can hangs from a bone 13 mm beside its own middle), the
// shell's own axis in a chamber. A scaled world is fine. False = a degenerate basis.
inline bool PartFlip(const float seat34[12], const float n[3], const float p[3], float S[12])
{
    const float e[3] = { p[0] - seat34[3], p[1] - seat34[7], p[2] - seat34[11] };
    float m[3], q[3], l2 = 0.0f;
    for (int c = 0; c < 3; ++c) {
        const float x = seat34[c], y = seat34[4 + c], z = seat34[8 + c], s2 = x * x + y * y + z * z;
        if (!(s2 > 1e-12f)) { return false; }
        m[c] = (x * n[0] + y * n[1] + z * n[2]) / std::sqrt(s2);
        q[c] = (x * e[0] + y * e[1] + z * e[2]) / s2;
        l2 += m[c] * m[c];
    }
    if (!(l2 > 1e-6f)) { return false; }
    const float s = 1.0f / std::sqrt(l2);
    for (float& v : m) { v *= s; }
    PlaneThrough(m, q, S);
    return true;
}

// what the virtual hand holds at M, as the right hand holds it
inline void HeldDraw(const float W[12], const float M[12], const float S[12], float out[12])
{
    float t[12];
    wm::Mul34(W, M, t);
    wm::Mul34(t, S, out);
}

// a direction on the other side of the plane (the rack stroke)
inline void Dir(const float n[3], const float v[3], float out[3])
{
    const float d = 2.0f * (n[0] * v[0] + n[1] * v[1] + n[2] * v[2]);
    for (int i = 0; i < 3; ++i) { out[i] = v[i] - d * n[i]; }
}

// The guns the RIGHT hand reloads when they are wielded left. Build 1: every hand part on the centre plane (the Commando: a handle on each side). Build 2
// (trace 20261213_1530_f5b3b2_side_part_guns): + the guns with a part on one side - the hand goes to the REAL part, in a pose of its own. The bows /
// crossbows stay out (Jay).
inline bool RightReloads(reload::Family f, const char* meshNorm)
{
    switch (f) {
        case reload::Family::Pistol:
        case reload::Family::DBarrel:
        case reload::Family::Break6:
        case reload::Family::Pump:
        case reload::Family::Gate:
        case reload::Family::Fuel: return true;
        case reload::Family::Smg:
        case reload::Family::Rifle: return meshNorm != nullptr;
        default: return false;
    }
}
// A charging handle off the centre plane: it needs a right-hand row of its own (reload_hands.h RackRowRightFor). Without one the gun stands down.
inline bool NeedsRightRow(reload::Family f, const char* meshNorm)
{
    if (!meshNorm) { return false; }
    if (f == reload::Family::Smg) { return !reload::guns_detail::EqNoCase(meshNorm, "wn_submachine_d"); }
    if (f == reload::Family::Rifle) {
        return !(reload::guns_detail::EqNoCase(meshNorm, "wn_rifle_d") || reload::guns_detail::EqNoCase(meshNorm, "wn_rifle_comando") ||
                 reload::guns_detail::EqNoCase(meshNorm, "wn_grenadelauncher_a"));
    }
    return false;
}

// The grip as the reload sees it. When the reload changes hands, the new hand's grip counts as open until it has been seen open once: a
// grip squeezed for something else takes no ammo, and a part the old hand held is let go.
struct GripLatch {
    bool right = false;
    bool waitRelease = false;
};
inline bool GripStep(GripLatch& g, bool right, bool down)
{
    if (right != g.right) {
        g.right = right;
        g.waitRelease = true;
    }
    if (!down) { g.waitRelease = false; }
    return down && !g.waitRelease;
}

// A press the reload owned, on a hand that has stopped reloading: its button stays withheld until the grip opens (else the game gets a
// press that began as a reload's). owned = the reload owned the press at the last poll; reloads = this hand still reloads.
inline bool KeepStep(bool& keep, bool owned, bool reloads, bool down)
{
    if (owned && !reloads) { keep = true; }
    if (!down) { keep = false; }
    return keep;
}

// A lane = a plane parallel to the gun's centre plane (unit normal n, through c), kept as its distance from it: the gun moves, the
// distance does not. n's sign must be the same at both ends (the Holder's own axis, never Normal()'s).
inline float LaneOf(const float n[3], const float c[3], const float p[3])
{
    return n[0] * (p[0] - c[0]) + n[1] * (p[1] - c[1]) + n[2] * (p[2] - c[2]);
}
inline void LaneW(const float n[3], const float c[3], float off, float W[12])
{
    const float p[3] = { c[0] + n[0] * off, c[1] + n[1] * off, c[2] + n[2] * off };
    PlaneThrough(n, p, W);
}

// the lock's answer for the RIGHT arm: the locked left hand bone (pos, r9 = row-major basis) mirrored on W
inline void LockedRight(const float W[12], const float pos[3], const float r9[9], float posR[3], float r9R[9])
{
    const float L[12] = { r9[0], r9[1], r9[2], pos[0], r9[3], r9[4], r9[5], pos[1], r9[6], r9[7], r9[8], pos[2] };
    float R[12];
    thm::Hand34(W, L, kWmHandC, R);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { r9R[3 * r + c] = R[4 * r + c]; }
        posR[r] = R[4 * r + 3];
    }
}

// The track a SPENT shell follows out of chamber s. The pulling hand mirrors on the gun's centre plane, so on a two-chamber gun the left
// track comes out of the right chamber: each shell takes the other one's track and leaves its own chamber.
inline int PullTrack(int s, bool twoChambers) { return twoChambers ? 1 - s : s; }


}  // namespace rflip
}  // namespace dlvr
