// drum_open.h - THE GRENADE LAUNCHER's DRUM comes out of, and goes into, its opening ANY WAY in the half circle left - up - right (pure, unit-tested:
// src_beta/src/tests/drum_open_test.cpp; trace docs/traces/20261213_1530_f5b3b2_side_part_guns.md). No game includes.
// Jay 2026-12-13: "you should be able to pull the mag out in a 180' half circle from its standing point in the launcher itself" + "we can increase the grab
// size". Measured on OUR mesh (wn_grenadelauncher_a_hq, scratch/f5b3b2_drum_opening.py): swept 130 mm out the drum meets 0 points of the gun in every direction from
// straight left over the top to straight right, and the gun's body 15 deg below either side.
// It stands in for the one line of magrail_logic.h: the same Decide / Draw, with the line's direction taken from the hand every update.
#pragma once

#include <cmath>

namespace dlvr {
namespace reload {
namespace drum {

// The gun's own left / up / forward in bone_clip's PARENT frame (bone_root at rest), and the drum in bone_clip's REST frame: its middle, its axis = the
// barrel line, its radius and half length. From the mesh file (bone worlds + the skinned drum's vertices).
constexpr float kLeft[3] = { -0.000425f, -1.000000f, -0.000584f };
constexpr float kUp[3] = { 0.959903f, -0.000244f, -0.280333f };
constexpr float kFwd[3] = { 0.280333f, -0.000679f, 0.959903f };
constexpr float kMid[3] = { 0.319222f, 0.001735f, 0.122456f };
constexpr float kRadiusM = 0.0641f, kHalfM = 0.0461f;

// the gun's left / up / forward in the world, unit, from bone_clip's parent's world (any scale). False = a degenerate matrix.
inline bool Frame(const float pw[12], float left[3], float up[3], float fwd[3])
{
    const float* in[3] = { kLeft, kUp, kFwd };
    float* out[3] = { left, up, fwd };
    for (int k = 0; k < 3; ++k) {
        float l2 = 0.0f;
        for (int r = 0; r < 3; ++r) {
            out[k][r] = pw[4 * r] * in[k][0] + pw[4 * r + 1] * in[k][1] + pw[4 * r + 2] * in[k][2];
            l2 += out[k][r] * out[k][r];
        }
        if (!(l2 > 1e-8f) || !std::isfinite(l2)) { return false; }
        const float s = 1.0f / std::sqrt(l2);
        for (int r = 0; r < 3; ++r) { out[k][r] *= s; }
    }
    return true;
}

// v (from the seat) as the opening allows it: a along the gun's left (either sign), b up (never below the seat). Returns how far v is from that place (m): what
// lies along the barrel or below.
inline float InOpening(const float v[3], const float left[3], const float up[3], float* a, float* b)
{
    const float pa = v[0] * left[0] + v[1] * left[1] + v[2] * left[2], u = v[0] * up[0] + v[1] * up[1] + v[2] * up[2];
    const float pb = u > 0.0f ? u : 0.0f;
    *a = pa;
    *b = pb;
    const float d[3] = { v[0] - pa * left[0] - pb * up[0], v[1] - pa * left[1] - pb * up[1], v[2] - pa * left[2] - pb * up[2] };
    return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

// the place (a, b) as a direction from the seat and the distance along it. At the seat: up, 0.
inline float Out(float a, float b, const float left[3], const float up[3], float dir[3])
{
    const float s = std::sqrt(a * a + b * b);
    for (int r = 0; r < 3; ++r) { dir[r] = s > 1e-5f ? (a * left[r] + b * up[r]) / s : up[r]; }
    return s;
}

// p's distance from the drum's surface (0 inside it): a cylinder about the barrel line
inline float ToSurface(const float p[3], const float mid[3], const float fwd[3])
{
    const float d[3] = { p[0] - mid[0], p[1] - mid[1], p[2] - mid[2] };
    const float z = d[0] * fwd[0] + d[1] * fwd[1] + d[2] * fwd[2];
    const float e[3] = { d[0] - z * fwd[0], d[1] - z * fwd[1], d[2] - z * fwd[2] };
    const float r = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) - kRadiusM, l = std::fabs(z) - kHalfM;
    const float dr = r > 0.0f ? r : 0.0f, dl = l > 0.0f ? l : 0.0f;
    return std::sqrt(dr * dr + dl * dl);
}

// the grab's distance: to the drum's surface, less 4 mm - so the zone (reload_grab_m + kGrabWidenM) holds all of the old ball round Jay's dot on its left face
constexpr float kGrabSlackM = 0.004f;
inline float GrabDist(const float p[3], const float mid[3], const float fwd[3])
{
    const float d = ToSurface(p, mid, fwd) - kGrabSlackM;
    return d > 0.0f ? d : 0.0f;
}

// ---- THE DRUM GOING IN (Jay after RUN LR12: "it'll only register on the left side ... The same adjustment needs to be made for putting the mag back IN").
// bone_clip's origin is 342 mm from the drum: 5 deg of hand turn moves it 30 mm, against a 50 mm capture. So a drum is measured at its own MIDDLE, its turn about the
// barrel line is free - the mesh is the same every 60 deg (median 0.12 mm) - and only its axis has to point along the barrel.
constexpr float kFwdMag[3] = { -0.827178f, -0.000678f, 0.561940f };   // the gun's forward / up / left in bone_clip's REST frame
constexpr float kUpMag[3] = { 0.561940f, -0.000243f, 0.827178f };
constexpr float kLeftMag[3] = { 0.000425f, -1.000000f, -0.000582f };

// v (bone_clip's frame) in the world, turned only, unit
inline void Dir(const float M[12], const float v[3], float o[3])
{
    float l2 = 0.0f;
    for (int r = 0; r < 3; ++r) {
        o[r] = M[4 * r] * v[0] + M[4 * r + 1] * v[1] + M[4 * r + 2] * v[2];
        l2 += o[r] * o[r];
    }
    const float s = l2 > 1e-12f ? 1.0f / std::sqrt(l2) : 0.0f;
    for (int r = 0; r < 3; ++r) { o[r] *= s; }
}
inline void Middle(const float M[12], float o[3])
{
    for (int r = 0; r < 3; ++r) { o[r] = M[4 * r] * kMid[0] + M[4 * r + 1] * kMid[1] + M[4 * r + 2] * kMid[2] + M[4 * r + 3]; }
}
// the same pose with its place told at the drum's middle, and back (the part's scale is kept in the columns)
inline void AtMiddle(const float M[12], float o[12])
{
    float m[3];
    Middle(M, m);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { o[4 * r + c] = M[4 * r + c]; }
        o[4 * r + 3] = m[r];
    }
}
inline void FromMiddle(const float M[12], float o[12])
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) { o[4 * r + c] = M[4 * r + c]; }
        o[4 * r + 3] = M[4 * r + 3] - (M[4 * r] * kMid[0] + M[4 * r + 1] * kMid[1] + M[4 * r + 2] * kMid[2]);
    }
}
// M turned by a (rad) about the unit axis ax through p
inline void Turned(const float M[12], const float ax[3], const float p[3], float a, float o[12])
{
    const float c = std::cos(a), s = std::sin(a), C = 1.0f - c;
    const float R[9] = { c + ax[0] * ax[0] * C, ax[0] * ax[1] * C - ax[2] * s, ax[0] * ax[2] * C + ax[1] * s,
                         ax[1] * ax[0] * C + ax[2] * s, c + ax[1] * ax[1] * C, ax[1] * ax[2] * C - ax[0] * s,
                         ax[2] * ax[0] * C - ax[1] * s, ax[2] * ax[1] * C + ax[0] * s, c + ax[2] * ax[2] * C };
    const float d[3] = { M[3] - p[0], M[7] - p[1], M[11] - p[2] };
    float q[12];
    for (int r = 0; r < 3; ++r) {
        for (int k = 0; k < 3; ++k) { q[4 * r + k] = R[3 * r] * M[k] + R[3 * r + 1] * M[4 + k] + R[3 * r + 2] * M[8 + k]; }
        q[4 * r + 3] = R[3 * r] * d[0] + R[3 * r + 1] * d[1] + R[3 * r + 2] * d[2] + p[r];
    }
    for (int i = 0; i < 12; ++i) { o[i] = q[i]; }
}
// the angle (deg) between the two drums' axes: 0 = along the barrel, 180 = back to front
inline float TiltDeg(const float seat[12], const float M[12])
{
    float a[3], b[3];
    Dir(seat, kFwdMag, a);
    Dir(M, kFwdMag, b);
    const float c = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    const float x[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    return std::atan2(std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]), c) * 57.2957795f;
}
// the seat turned k x 60 deg about the drum's own axis: the same drum to look at
constexpr float kStepRad = 1.04719755f;
inline void SeatTurned(const float seat[12], int k, float o[12])
{
    float ax[3], m[3];
    Dir(seat, kFwdMag, ax);
    Middle(seat, m);
    Turned(seat, ax, m, kStepRad * static_cast<float>(k), o);
}
// which of the six turns a held drum is nearest to (its turn about the barrel line only)
inline int NearestTurn(const float seat[12], const float M[12])
{
    float f[3], u[3], h[3];
    Dir(seat, kFwdMag, f);
    Dir(seat, kUpMag, u);
    Dir(M, kUpMag, h);
    const float x[3] = { u[1] * h[2] - u[2] * h[1], u[2] * h[0] - u[0] * h[2], u[0] * h[1] - u[1] * h[0] };
    const float s = x[0] * f[0] + x[1] * f[1] + x[2] * f[2];
    const float hf = h[0] * f[0] + h[1] * f[1] + h[2] * f[2], uf = u[0] * f[0] + u[1] * f[1] + u[2] * f[2];
    const float c = u[0] * h[0] + u[1] * h[1] + u[2] * h[2] - hf * uf;
    if (!std::isfinite(s) || !std::isfinite(c)) { return 0; }
    return static_cast<int>(std::lround(std::atan2(s, c) / kStepRad));
}

}  // namespace drum
}  // namespace reload
}  // namespace dlvr
