// gunshot_fingers.h - A REVOLVER WIELDED LEFT PLAYS THE GAME's OWN PER-SHOT HAND (pure, unit-tested: src_beta/src/tests/gunshot_fingers_test.cpp; trace
// docs/traces/20261213_1610_left_revolver_shot.md). No game includes.
// Jay 2026-12-13: "Whilst in the right hand, it has an animation per shot of the recoil & cocking the hammer back with the right thumb". Held left, the fingers are the family's
// fixed ready hold and the engine computes no clip for the free right hand, so the Shot clip itself is played here: gun_shot_fingers.inc, every frame mirrored.
// The clips start and end on the ready hold; a short ease at each end takes up what is left (the Walker's trigger finger, 10 deg).
#pragma once

#include <cmath>

namespace dlvr {

#include "gun_shot_fingers.inc"

namespace gunshot {

constexpr float kEaseInFrames = 2.0f, kEaseOutFrames = 6.0f;

// the clip of a gun family (gun_family_fingers.inc's index), -1 = none: that gun keeps its fixed hold
inline int ShotOfFam(int fam)
{
    for (int s = 0; s < kGunShotCount; ++s) {
        if (kGunShotFam[s] == fam) { return s; }
    }
    return -1;
}

// (x y z w) -> 3x3 row-major; any length
inline void QuatToMat(const float q[4], float m[9])
{
    const float n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    const float s = n > 1e-12f ? 2.0f / n : 0.0f;
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1.0f - s * (y * y + z * z); m[1] = s * (x * y - z * w);        m[2] = s * (x * z + y * w);
    m[3] = s * (x * y + z * w);        m[4] = 1.0f - s * (x * x + z * z); m[5] = s * (y * z - x * w);
    m[6] = s * (x * z - y * w);        m[7] = s * (y * z + x * w);        m[8] = 1.0f - s * (x * x + y * y);
}

inline void MatToQuat(const float m[9], float q[4])
{
    const float t = m[0] + m[4] + m[8];
    if (t > 0.0f) {
        const float s = std::sqrt(t + 1.0f) * 2.0f;
        q[0] = (m[7] - m[5]) / s; q[1] = (m[2] - m[6]) / s; q[2] = (m[3] - m[1]) / s; q[3] = 0.25f * s;
        return;
    }
    int i = 0;
    if (m[4] > m[0]) { i = 1; }
    if (m[8] > m[4 * i]) { i = 2; }
    const int j = (i + 1) % 3, k = (i + 2) % 3;
    const float r = 1.0f + m[4 * i] - m[4 * j] - m[4 * k];
    const float s = std::sqrt(r > 1e-12f ? r : 1e-12f) * 2.0f;
    q[i] = 0.25f * s;
    q[j] = (m[3 * j + i] + m[3 * i + j]) / s;
    q[k] = (m[3 * k + i] + m[3 * i + k]) / s;
    q[3] = (m[3 * k + j] - m[3 * j + k]) / s;
}

// a -> b by t on the short way round (normalised lerp: the steps here are a few degrees)
inline void Nlerp(const float a[4], const float b[4], float t, float o[4])
{
    const float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const float s = d < 0.0f ? -t : t;
    float l = 0.0f;
    for (int i = 0; i < 4; ++i) {
        o[i] = (1.0f - t) * a[i] + s * b[i];
        l += o[i] * o[i];
    }
    const float n = l > 1e-12f ? 1.0f / std::sqrt(l) : 0.0f;
    for (int i = 0; i < 4; ++i) { o[i] *= n; }
}

// Pin j (the 17 left pins' order) of clip `shot`, ageS seconds after the shot; holdR / holdT = the fixed hold it stands in for. False = no shot plays (the caller keeps the hold).
// COST: two table reads, two nlerps, one quaternion each way.
inline bool Pin(int shot, int j, float ageS, const float holdR[9], const float holdT[3], float R[9], float T[3])
{
    if (shot < 0 || shot >= kGunShotCount || j < 0 || j >= 17 || !(ageS >= 0.0f)) { return false; }
    const int n = kGunShotFrames[shot];
    const float f = ageS * kGunShotFps, last = static_cast<float>(n - 1);
    if (!(f <= last + 1e-3f)) { return false; }
    int k = static_cast<int>(f);
    if (k > n - 2) { k = n - 2; }
    float u = f - static_cast<float>(k);
    u = u > 1.0f ? 1.0f : u;
    const float* a = kGunShotPin[kGunShotStart[shot] + k][j];
    const float* b = kGunShotPin[kGunShotStart[shot] + k + 1][j];
    float q[4], h[4], o[4];
    Nlerp(a, b, u, q);
    float w = f / kEaseInFrames;
    const float e = (last - f) / kEaseOutFrames;
    w = w < e ? w : e;
    w = w < 0.0f ? 0.0f : w > 1.0f ? 1.0f : w;
    MatToQuat(holdR, h);
    Nlerp(h, q, w, o);
    QuatToMat(o, R);
    for (int i = 0; i < 3; ++i) { T[i] = (1.0f - w) * holdT[i] + w * ((1.0f - u) * a[4 + i] + u * b[4 + i]); }
    return true;
}

}  // namespace gunshot
}  // namespace dlvr
