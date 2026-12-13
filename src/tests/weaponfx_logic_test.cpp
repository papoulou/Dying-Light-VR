// weaponfx_logic_test.cpp - proves weaponfx_logic.h (trace docs/traces/20261211_1603_weapon_fx_follow.md).
// Build + run: cl /nologo /EHsc /std:c++17 /I ..\ovr2xr weaponfx_logic_test.cpp && weaponfx_logic_test.exe
#include <cmath>
#include <cstdio>

#include "weaponfx_logic.h"

using namespace dlvr::wfx;

static int g_fail = 0;
static void Check(bool ok, const char* what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) { ++g_fail; }
}

static void RotZ(double deg, const double t[3], float m[12])
{
    const double r = deg * 3.14159265358979323846 / 180.0, c = std::cos(r), s = std::sin(r);
    const float v[12] = { (float)c, (float)-s, 0, (float)t[0], (float)s, (float)c, 0, (float)t[1], 0, 0, 1, (float)t[2] };
    for (int k = 0; k < 12; ++k) { m[k] = v[k]; }
}
static void RotX(double deg, const double t[3], float m[12])
{
    const double r = deg * 3.14159265358979323846 / 180.0, c = std::cos(r), s = std::sin(r);
    const float v[12] = { 1, 0, 0, (float)t[0], 0, (float)c, (float)-s, (float)t[1], 0, (float)s, (float)c, (float)t[2] };
    for (int k = 0; k < 12; ++k) { m[k] = v[k]; }
}
static double MaxDiff(const float a[12], const float b[12])
{
    double d = 0;
    for (int k = 0; k < 12; ++k) { d = std::fmax(d, std::fabs((double)a[k] - (double)b[k])); }
    return d;
}

int main()
{
    // the engine's own product, by hand: A = translate(1,2,3), B = rotZ 90 -> A x B keeps B's rotation, translation A.t + A.R*B.t
    {
        const double ta[3] = { 1, 2, 3 }, tb[3] = { 0.5, 0, 0 }, z[3] = { 0, 0, 0 };
        float A[12], B[12], O[12];
        RotZ(0, ta, A);
        RotZ(90, tb, B);
        Mul34(A, B, O);
        Check(std::fabs(O[3] - 1.5f) < 1e-6 && std::fabs(O[7] - 2.0f) < 1e-6 && std::fabs(O[11] - 3.0f) < 1e-6,
              "Mul34 translation = A.R*B.t + A.t (engine dl_Mtx34Mul order)");
        float B2[12];
        RotZ(90, z, B2);
        float O2[12];
        Mul34(B2, A, O2);   // rotZ90 x translate(1,2,3): translation rotated -> (-2, 1, 3)
        Check(std::fabs(O2[3] + 2.0f) < 1e-5 && std::fabs(O2[7] - 1.0f) < 1e-5, "Mul34 is NOT commutative (negative control)");
    }
    // inverse round trip, with scale
    {
        const double t[3] = { 0.3, -1.2, 4.0 };
        float M[12], I[12], P[12];
        RotZ(37, t, M);
        for (int r = 0; r < 3; ++r) { M[r * 4 + 0] *= 1.25f; }   // scale column 0
        Check(Inverse34(M, I), "Inverse34 succeeds on a scaled rigid transform");
        Mul34(M, I, P);
        const float Id[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
        Check(MaxDiff(P, Id) < 1e-5, "M x inverse(M) = identity");
        const float S[12] = { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
        float J[12];
        Check(!Inverse34(S, J), "Inverse34 refuses a singular 3x3");
    }
    // THE CASE: root = holder x O, O = rotX 10.82 deg (INV-199's melee angle), no translation (INV-199: 0.0000 m)
    {
        const double th[3] = { 1.0, -2.0, 0.7 }, z[3] = { 0, 0, 0 };
        float H[12], O[12], R[12];
        RotZ(63.0, th, H);
        RotX(10.82, z, O);
        Mul34(H, O, R);
        float off[12];
        float ang = -1, tl = -1;
        Check(OffsetFromPair(H, R, off, &ang, &tl), "OffsetFromPair succeeds");
        Check(MaxDiff(off, O) < 1e-5, "offset = the authored holder->root rotation");
        Check(std::fabs(ang - 10.82f) < 0.01f, "offset angle = 10.82 deg");
        Check(tl < 1e-5f, "offset translation = 0");
        // the effect world the engine will compute: holder x offset == root
        float W[12];
        Mul34(H, off, W);
        Check(MaxDiff(W, R) < 1e-5, "holderWorld x offset = rootWorld (flat is unchanged)");
        // a MOVED holder (our VR placement) carries the effect with it
        const double th2[3] = { -0.4, 0.9, 1.6 };
        float H2[12], W2[12], R2[12];
        RotZ(-20.0, th2, H2);
        Mul34(H2, off, W2);
        Mul34(H2, O, R2);
        Check(MaxDiff(W2, R2) < 1e-5, "moved holder: the effect sits where the root would sit on the placed weapon");
        // negative control: the pair swapped gives the inverse rotation, not O
        float bad[12];
        OffsetFromPair(R, H, bad, &ang, &tl);
        Check(MaxDiff(bad, O) > 1e-2, "swapped pair is NOT the offset (the order matters)");
    }
    std::printf("%s (%d failure(s))\n", g_fail ? "FAILED" : "ALL PASS", g_fail);
    return g_fail ? 1 : 0;
}
