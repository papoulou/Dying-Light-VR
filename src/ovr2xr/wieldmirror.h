// F5b stage 1 (plan docs/superpowers/plans/2026-12-11-f5b-stage1-left-wield-guns.md Task 3, trace
// docs/traces/20261211_1820_f5b_pure_mirror_trigswap.md): the LEFT-WIELDED GUN's mirror, pure. Constants generated and checked
// offline by tools/wield_mirror.py against the 13 lid gun rows Jay approved (wieldmirror_consts.inc). Every matrix is 3x4 row-major.
//   Hold:   the gun's Holder in the LEFT drawn socket frame = inv(C_D) x P x F_k, P = the game's live right hold (Holder in the RIGHT
//           drawn socket frame), F_k = the reflection of the Holder's own axis k (L1's rule; two reflections -> a proper placement).
//   Finger: a pin's left local = inv(C_parent) x right local x C_pin (lid_item_poses.py's C2 rule).
// C matrices are orthogonal (C_D and C_x hold the body mirror: det -1), so their inverse is [R^T | -R^T t].
#pragma once

#include "wieldmirror_consts.inc"

namespace dlvr {
namespace wm {

// out = a x b (3x4 rigid / reflection compose, row-major)
inline void Mul34(const float* a, const float* b, float* out)
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            out[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.0f);
        }
    }
}

// out = inverse of an orthogonal 3x4: [R^T | -R^T t]
inline void InvOrtho34(const float* m, float* out)
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { out[4 * r + c] = m[4 * c + r]; }
    }
    for (int r = 0; r < 3; ++r) {
        out[4 * r + 3] = -(out[4 * r] * m[3] + out[4 * r + 1] * m[7] + out[4 * r + 2] * m[11]);
    }
}

// The Holder-frame axis (a column of P's rotation) most parallel to the body's mirror normal - a CROSS-CHECK against kWmAxis only.
inline int Axis(const float P[12])
{
    int best = 0;
    float bestDot = -1.0f;
    for (int j = 0; j < 3; ++j) {
        const float d = P[j] * kWmNormal[0] + P[4 + j] * kWmNormal[1] + P[8 + j] * kWmNormal[2];
        const float a = d < 0.0f ? -d : d;
        if (a > bestDot) { bestDot = a; best = j; }
    }
    return best;
}

// X = inv(C_D) x P x F_k
inline void Hold(const float P[12], int k, float X[12])
{
    float PF[12];
    for (int i = 0; i < 12; ++i) { PF[i] = P[i]; }
    for (int r = 0; r < 3; ++r) { PF[4 * r + k] = -PF[4 * r + k]; }   // P x F_k: column k of the rotation negated, translation kept
    float iC[12];
    InvOrtho34(kWmChh, iC);
    Mul34(iC, PF, X);
}

// Lloc = inv(C_parent) x Rloc x C_pin; the parent is another pin (kWmPinParent) or the hand (-1, kWmHandC)
inline void Finger(int pin, const float Rloc[12], float Lloc[12])
{
    const int p = kWmPinParent[pin];
    float iC[12], t[12];
    InvOrtho34(p >= 0 ? kWmPinC[p] : kWmHandC, iC);
    Mul34(iC, Rloc, t);
    Mul34(t, kWmPinC[pin], Lloc);
}

}  // namespace wm
}  // namespace dlvr
