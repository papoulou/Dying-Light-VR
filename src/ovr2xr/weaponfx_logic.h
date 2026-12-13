// weaponfx_logic.h - the arithmetic of the weapon-effect relink (trace docs/traces/20261211_1603_weapon_fx_follow.md), pure, so
// tests/weaponfx_logic_test.cpp can prove it without the game.
//
// MATRIX CONVENTION = THE ENGINE'S (read, not assumed): mtx34 row-major 3x4, m[r*4+c], translation in m[3] / m[7] / m[11];
// dl_Mtx34Mul(out, A, B) = A x B with translation A.R*B.t + A.t (engine +672290, re_analysis/wfx6_link_engine.c:1154-1167).
// The FX link's per-update world is resolver(element) x local (+1D2A30, wfx6 :643-669), so for the effect to sit on the ROOT while
// linked to `holder`: local = inverse(holderWorld) x rootWorld.
#pragma once

#include <cmath>

namespace dlvr {
namespace wfx {

// out = a x b (the engine's dl_Mtx34Mul order). out may not alias a or b.
inline void Mul34(const float a[12], const float b[12], float out[12])
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            float v = a[r * 4 + 0] * b[0 * 4 + c] + a[r * 4 + 1] * b[1 * 4 + c] + a[r * 4 + 2] * b[2 * 4 + c];
            if (c == 3) { v += a[r * 4 + 3]; }
            out[r * 4 + c] = v;
        }
    }
}

// General affine inverse (the 3x3 may carry scale). False when the 3x3 is singular or not finite.
inline bool Inverse34(const float m[12], float out[12])
{
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    const double det = a * A + b * B + c * C;
    if (!(std::fabs(det) > 1e-12) || !std::isfinite(det)) { return false; }
    const double k = 1.0 / det;
    const double r[9] = { A * k, -(b * i - c * h) * k, (b * f - c * e) * k,
                          B * k, (a * i - c * g) * k, -(a * f - c * d) * k,
                          C * k, -(a * h - b * g) * k, (a * e - b * d) * k };
    const double t[3] = { m[3], m[7], m[11] };
    for (int row = 0; row < 3; ++row) {
        out[row * 4 + 0] = static_cast<float>(r[row * 3 + 0]);
        out[row * 4 + 1] = static_cast<float>(r[row * 3 + 1]);
        out[row * 4 + 2] = static_cast<float>(r[row * 3 + 2]);
        out[row * 4 + 3] = static_cast<float>(-(r[row * 3 + 0] * t[0] + r[row * 3 + 1] * t[1] + r[row * 3 + 2] * t[2]));
    }
    for (int k2 = 0; k2 < 12; ++k2) {
        if (!std::isfinite(out[k2])) { return false; }
    }
    return true;
}

// The rotation angle (degrees) of a 3x4's 3x3 after normalising each column (strips scale). -1 if a column is degenerate.
inline float RotAngleDeg(const float m[12])
{
    double R[9];
    for (int c = 0; c < 3; ++c) {
        const double x = m[0 * 4 + c], y = m[1 * 4 + c], z = m[2 * 4 + c];
        const double n = std::sqrt(x * x + y * y + z * z);
        if (!(n > 1e-9)) { return -1.0f; }
        R[0 * 3 + c] = x / n; R[1 * 3 + c] = y / n; R[2 * 3 + c] = z / n;
    }
    double cs = (R[0] + R[4] + R[8] - 1.0) * 0.5;
    if (cs > 1.0) { cs = 1.0; }
    if (cs < -1.0) { cs = -1.0; }
    return static_cast<float>(std::acos(cs) * 57.29577951308232);
}

// offset = inverse(holderWorld) x rootWorld; angDeg / transLen = its rotation angle and translation length (the log's control:
// INV-199 measured the root on the handholder at 0.0000 m and 10.82 deg on a melee weapon, ~0 deg on the guitar / Volkatronix).
inline bool OffsetFromPair(const float holderW[12], const float rootW[12], float out[12], float* angDeg, float* transLen)
{
    float inv[12];
    if (!Inverse34(holderW, inv)) { return false; }
    Mul34(inv, rootW, out);
    for (int k = 0; k < 12; ++k) {
        if (!std::isfinite(out[k])) { return false; }
    }
    if (angDeg) { *angDeg = RotAngleDeg(out); }
    if (transLen) { *transLen = std::sqrt(out[3] * out[3] + out[7] * out[7] + out[11] * out[11]); }
    return true;
}

}  // namespace wfx
}  // namespace dlvr
