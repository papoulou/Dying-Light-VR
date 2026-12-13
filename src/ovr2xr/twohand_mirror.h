// F5b stage 2 (plan docs/superpowers/plans/2026-12-11-f5b-stage2-left-twohand.md Task 1, trace docs/traces/20261211_2130_f5b2_mirror_math.md):
// the RIGHT support hand of a gun wielded LEFT, pure. Every support target is computed as today for a (virtual) LEFT support hand on the
// gun as placed, then reflected onto the right hand about the plane stage 1 mirrors the gun on (the Holder's axis kWmAxis through its
// origin). Every matrix is 3x4 row-major. Checked by src_beta/src/tests/twohand_mirror_test.cpp on the 13 lid gun rows.
//   point:   p_R = W p_L
//   hand:    R_R = W x R_L x inv(C)            (C = kWmHandC for the hand bone; kWmChh for the drawn socket frame)
//   palm:    an offset in the left hand's frame -> the right's = kWmHandC x p_L
//   finger:  Rloc = C_parent x Lloc x inv(C_pin)   (the inverse of wm::Finger)
#pragma once

#include <cmath>

#include "twohand_logic.h"
#include "wieldmirror.h"

namespace dlvr {
namespace thm {

// The world reflection about the plane through frame34's origin whose normal is frame34's column k (normalised):
// W = [I - 2 n n^T | 2 n (n . o)]. False (W untouched) if that column is shorter than 1e-6.
inline bool Plane(const float frame34[12], int k, float W[12])
{
    if (k < 0 || k > 2) { return false; }
    const float cx = frame34[k], cy = frame34[4 + k], cz = frame34[8 + k];
    const float len = std::sqrt(cx * cx + cy * cy + cz * cz);
    if (!(len > 1e-6f)) { return false; }
    const float n[3] = { cx / len, cy / len, cz / len };
    const float d = n[0] * frame34[3] + n[1] * frame34[7] + n[2] * frame34[11];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { W[4 * r + c] = (r == c ? 1.0f : 0.0f) - 2.0f * n[r] * n[c]; }
        W[4 * r + 3] = 2.0f * n[r] * d;
    }
    return true;
}

inline void Point(const float W[12], const float p[3], float out[3])
{
    for (int r = 0; r < 3; ++r) { out[r] = W[4 * r] * p[0] + W[4 * r + 1] * p[1] + W[4 * r + 2] * p[2] + W[4 * r + 3]; }
}

// R = W x L x inv(C)
inline void Hand34(const float W[12], const float L34[12], const float C34[12], float R34[12])
{
    float iC[12], t[12];
    wm::InvOrtho34(C34, iC);
    wm::Mul34(W, L34, t);
    wm::Mul34(t, iC, R34);
}

// the rotation of Hand34 with the hand bone's C (kWmHandC)
inline void HandRot(const float W[12], const float L9[9], float R9[9])
{
    const float L34[12] = { L9[0], L9[1], L9[2], 0.0f, L9[3], L9[4], L9[5], 0.0f, L9[6], L9[7], L9[8], 0.0f };
    float R34[12];
    Hand34(W, L34, kWmHandC, R34);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { R9[3 * r + c] = R34[4 * r + c]; }
    }
}

// an offset in the LEFT hand bone's frame -> the same point in the RIGHT hand bone's frame
inline void PalmToRight(const float pL[3], float pR[3])
{
    Point(kWmHandC, pL, pR);
}

// Rloc = C_parent x Lloc x inv(C_pin); the parent is another pin (kWmPinParent) or the hand (-1, kWmHandC)
inline void FingerToRight(int pin, const float Lloc[12], float Rloc[12])
{
    const int p = kWmPinParent[pin];
    float iC[12], t[12];
    wm::InvOrtho34(kWmPinC[pin], iC);
    wm::Mul34(p >= 0 ? kWmPinC[p] : kWmHandC, Lloc, t);
    wm::Mul34(t, iC, Rloc);
}

// ---- the runtime's right support hand (twohand.cpp; trace docs/traces/20261212_1030_f5b2_flip_and_rifle_grips.md). "lead" = the hand
// that holds the gun, as DRAWN (basis + achieved handholder). Checked by src_beta/src/tests/twohand_flip_test.cpp. ----

inline void To34(const twohand::Xf& x, float m[12])
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { m[4 * r + c] = x.R[3 * r + c]; }
        m[4 * r + 3] = x.t[r];
    }
}

// W for this update: the gun's Holder now = the lead frame now x the Holder latched in it (mirRel, twohand::LatchRel). False = degenerate.
inline bool PlaneNow(const twohand::Xf& lead, const twohand::Xf& mirRel, float W[12])
{
    twohand::Xf f = lead;
    if (!twohand::Ortho3(lead.R, f.R)) { return false; }
    float m[12];
    To34(twohand::XfMul(f, mirRel), m);
    return Plane(m, kWmAxis, W);
}

// L = W x R x C - the inverse of Hand34 (W is its own inverse)
inline void ToLeft34(const float W[12], const float R34[12], const float C34[12], float L34[12])
{
    float t[12];
    wm::Mul34(W, R34, t);
    wm::Mul34(t, C34, L34);
}

// the RIGHT support hand as the left-hand code expects one: its drawn basis + achieved handholder (the drawn SOCKET frame, so stage 1's
// socket constant kWmChh) mirrored to the left
inline void VirtualLeft(const float W[12], const float drawnR[9], const float achievedR[3], float drawnL[9], float achievedL[3])
{
    const float S[12] = { drawnR[0], drawnR[1], drawnR[2], achievedR[0], drawnR[3], drawnR[4], drawnR[5], achievedR[1],
                          drawnR[6], drawnR[7], drawnR[8], achievedR[2] };
    float L[12];
    ToLeft34(W, S, kWmChh, L);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { drawnL[3 * r + c] = L[4 * r + c]; }
        achievedL[r] = L[4 * r + 3];
    }
}

// twohand::StandardCWorld for the right hand: the cWorld whose DRAWN right hand is the mirror of the left one (frame x std)
inline bool StandardRight(const float W[12], const float frame[9], twohand::Q4 std4, const float grip[9], const float post[9], float out[9])
{
    float sm[9], dl[9], dr[9];
    twohand::QToMat3(twohand::QNorm(std4), sm);
    twohand::M3Mul(frame, sm, dl);
    HandRot(W, dl, dr);
    return twohand::StandardCWorld(dr, twohand::Q4{ 0.0f, 0.0f, 0.0f, 1.0f }, grip, post, out);
}

// twohand::PinLeftHand for the right hand: its wrist for the mirror of the left's pin point (lead x rel). hhL12 = the LEFT authored
// l_handholder local ON PURPOSE (ledger, Task 2 ruling): the right's own sits 3.9 mm off the mirror.
inline bool PinRight(const float W[12], const twohand::Xf& lead, const twohand::Xf& rel, const float hhL12[12], const float palm[3],
                     const float grip[9], const float post[9], const float cWorldIn[9], twohand::PinOut* out, const char** why)
{
    twohand::Xf f = lead;
    if (!twohand::Ortho3(lead.R, f.R)) { *why = "the gun hand's drawn basis is degenerate"; return false; }
    static const float kHh0[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    const twohand::Xf id = { { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, { 0, 0, 0 } };
    twohand::Xf tgt = id;
    Point(W, twohand::XfMul(f, rel).t, tgt.t);
    const float pL[3] = { hhL12[3] + palm[0], hhL12[7] + palm[1], hhL12[11] + palm[2] };
    float pR[3];
    PalmToRight(pL, pR);
    return twohand::PinLeftHand(tgt, id, kHh0, pR, grip, post, cWorldIn, out, why);
}

}  // namespace thm
}  // namespace dlvr
