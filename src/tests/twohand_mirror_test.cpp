// Standalone unit test for src_beta/src/ovr2xr/twohand_mirror.h - NOT part of the DLL build (plan 2026-12-11-f5b-stage2-left-twohand
// Task 1, trace docs/traces/20261211_2130_f5b2_mirror_math.md). Vectors: the 13 lid gun rows (wieldmirror_vectors.inc, stage 1's).
// Exit code = number of failures.
#include "twohand_mirror.h"

#include <cmath>
#include <cstdio>

#include "wieldmirror_vectors.inc"

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

// wieldmirror_test.cpp :23-42's metrics: the angle between two 3x4 rotations (atan2 form) and the distance between their translations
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
    const double c = (R[0][0] + R[1][1] + R[2][2] - 1.0) / 2.0;
    return std::atan2(s, c) * 57.29577951308232;
}
static double DistMm(const float* a, const float* b)
{
    const double dx = a[3] - b[3], dy = a[7] - b[7], dz = a[11] - b[11];
    return std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0;
}
static double Det9(const float* m, int stride)   // stride 3 (3x3) or 4 (3x4)
{
    const float* r0 = m;
    const float* r1 = m + stride;
    const float* r2 = m + 2 * stride;
    return static_cast<double>(r0[0]) * (r1[1] * r2[2] - r1[2] * r2[1]) - r0[1] * (r1[0] * r2[2] - r1[2] * r2[0]) +
           r0[2] * (r1[0] * r2[1] - r1[1] * r2[0]);
}
static const float kI34[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };

static void PlaneIsAReflection(double* worst)
{
    for (int i = 0; i < kWmVecCount; ++i) {
        const float* F = kWmVecs[i].P;
        for (int k = 0; k < 3; ++k) {
            float W[12], WW[12];
            CHECK(dlvr::thm::Plane(F, k, W));
            dlvr::wm::Mul34(W, W, WW);
            for (int e = 0; e < 12; ++e) {
                const double d = std::fabs(WW[e] - kI34[e]);
                if (d > *worst) { *worst = d; }
                CHECK(d <= 1e-5);
            }
            const double det = Det9(W, 4);
            CHECK(det >= -1.0001 && det <= -0.9999);
            const float o[3] = { F[3], F[7], F[11] };
            float oo[3];
            dlvr::thm::Point(W, o, oo);
            for (int r = 0; r < 3; ++r) { CHECK(std::fabs(oo[r] - o[r]) <= 1e-6); }
            // origin + column k -> origin - column k
            const float a[3] = { o[0] + F[k], o[1] + F[4 + k], o[2] + F[8 + k] };
            float aa[3];
            dlvr::thm::Point(W, a, aa);
            for (int r = 0; r < 3; ++r) { CHECK(std::fabs(aa[r] - (o[r] - F[4 * r + k])) <= 1e-5); }
        }
    }
    // a degenerate column is refused
    const float Z[12] = { 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0 };
    float W[12];
    CHECK(!dlvr::thm::Plane(Z, 0, W));
}

// The socket frame in the gun's frame: stage 1's X = inv(C_D) x P x F_k  =>  inv(P) = F_k x inv(X) x inv(C_D) = Hand34(F_k, inv(X), C_D).
static void HandControl13(double* worstMm, double* worstDeg, double* minWrong)
{
    for (int i = 0; i < kWmVecCount; ++i) {
        const WmVec& v = kWmVecs[i];
        float iP[12], iX[12], Wk[12], R[12];
        dlvr::wm::InvOrtho34(v.P, iP);
        dlvr::wm::InvOrtho34(v.X, iX);
        CHECK(dlvr::thm::Plane(kI34, v.k, Wk));
        dlvr::thm::Hand34(Wk, iX, kWmChh, R);
        const double mm = DistMm(R, iP), deg = AngDeg(R, iP);
        if (mm > *worstMm) { *worstMm = mm; }
        if (deg > *worstDeg) { *worstDeg = deg; }
        CHECK(mm <= 0.1);
        CHECK(deg <= 0.1);
        // WrongAxisMisses: the next axis must miss by > 1 deg or > 1 mm on EVERY vector
        float Ww[12], Rw[12];
        CHECK(dlvr::thm::Plane(kI34, (v.k + 1) % 3, Ww));
        dlvr::thm::Hand34(Ww, iX, kWmChh, Rw);
        const double wa = AngDeg(Rw, iP), wmm = DistMm(Rw, iP);
        const double score = wa > wmm ? wa : wmm;
        if (score < *minWrong) { *minWrong = score; }
        CHECK(wa > 1.0 || wmm > 1.0);
    }
}

static void FingerControl13(double* worstDeg, double* worstMm, double* worstRt)
{
    for (int i = 0; i < kWmVecCount; ++i) {
        const WmVec& v = kWmVecs[i];
        bool noMirrorMissed = false;
        for (int j = 0; j < kWmPinCount; ++j) {
            float R[12];
            dlvr::thm::FingerToRight(j, v.pinL[j], R);
            const double deg = AngDeg(R, v.pinR[j]), mm = DistMm(R, v.pinR[j]);
            if (deg > *worstDeg) { *worstDeg = deg; }
            if (mm > *worstMm) { *worstMm = mm; }
            CHECK(deg <= 0.1);
            CHECK(mm <= 0.1);
            // round trip through stage 1's Finger
            float L[12], R2[12];
            dlvr::wm::Finger(j, v.pinR[j], L);
            dlvr::thm::FingerToRight(j, L, R2);
            for (int e = 0; e < 12; ++e) {
                const double d = std::fabs(R2[e] - v.pinR[j][e]);
                if (d > *worstRt) { *worstRt = d; }
                CHECK(d <= 1e-4);
            }
            // NoMirrorMisses: the left local taken unchanged as the right's
            if (AngDeg(v.pinL[j], v.pinR[j]) > 1.0) { noMirrorMissed = true; }
        }
        CHECK(noMirrorMissed);
    }
}

static void HandRotProper()
{
    for (int i = 0; i < kWmVecCount; ++i) {
        const WmVec& v = kWmVecs[i];
        float iX[12], Wk[12], L9[9], R9[9];
        dlvr::wm::InvOrtho34(v.X, iX);
        for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) { L9[3 * r + c] = iX[4 * r + c]; } }
        CHECK(Det9(L9, 3) > 0.9999 && Det9(L9, 3) < 1.0001);   // the input is proper (the control's own precondition)
        CHECK(dlvr::thm::Plane(kI34, v.k, Wk));
        dlvr::thm::HandRot(Wk, L9, R9);
        const double det = Det9(R9, 3);
        CHECK(det >= 0.9999 && det <= 1.0001);
    }
}

static void PalmRoundTrip()
{
    const float pL[3] = { -0.046f, 0.004f, -0.003f };
    float pR[3];
    dlvr::thm::PalmToRight(pL, pR);
    // back through kWmHandC's inverse
    float iC[12];
    dlvr::wm::InvOrtho34(kWmHandC, iC);
    for (int r = 0; r < 3; ++r) {
        const float back = iC[4 * r] * pR[0] + iC[4 * r + 1] * pR[1] + iC[4 * r + 2] * pR[2] + iC[4 * r + 3];
        CHECK(std::fabs(back - pL[r]) <= 1e-6);
    }
    // the mirror moves it: the left offset taken unchanged must differ (y flips under kWmHandC)
    CHECK(std::fabs(pR[1] - pL[1]) > 1e-3);
}

int main()
{
    double planeWorst = 0.0, hMm = 0.0, hDeg = 0.0, hWrong = 1e9, fDeg = 0.0, fMm = 0.0, fRt = 0.0;
    PlaneIsAReflection(&planeWorst);
    HandControl13(&hMm, &hDeg, &hWrong);
    FingerControl13(&fDeg, &fMm, &fRt);
    HandRotProper();
    PalmRoundTrip();
    std::printf("twohand_mirror: plane W*W-I worst %.2e | hand control worst %.4f mm / %.4f deg (wrong axis misses by >= %.2f) | "
                "fingers worst %.4f deg / %.4f mm, round trip %.2e | %d failures\n",
                planeWorst, hMm, hDeg, hWrong, fDeg, fMm, fRt, g_fail);
    return g_fail;
}
