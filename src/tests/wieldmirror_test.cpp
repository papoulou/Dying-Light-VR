// Standalone unit test for src_beta/src/ovr2xr/wieldmirror.h - NOT part of the DLL build (plan 2026-12-11-f5b-stage1-left-wield-guns
// Task 3, trace docs/traces/20261211_1820_f5b_pure_mirror_trigswap.md). Vectors: the 13 lid gun rows (tools/wield_mirror.py ->
// wieldmirror_vectors.inc). Exit code = number of failures.
#include "wieldmirror.h"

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

// the angle between two 3x4 row-major rotations (deg): R = A B^T, atan2(|skew| / 2, (tr - 1) / 2) - tools/lid_item_poses.py :41's
// metric. NOT acos of the trace: near 0 deg acos turns a 3e-6 float rounding of the trace into 0.14 deg (seen on the first run).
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

int main()
{
    double worstMm = 0.0, worstDeg = 0.0, worstFDeg = 0.0, worstFMm = 0.0, minWrong = 1e9;
    for (int i = 0; i < kWmVecCount; ++i) {
        const WmVec& v = kWmVecs[i];
        // the live cross-check axis agrees with the generated constant and the row's own
        CHECK(dlvr::wm::Axis(v.P) == v.k);
        CHECK(v.k == kWmAxis);
        float X[12];
        dlvr::wm::Hold(v.P, kWmAxis, X);
        const double mm = DistMm(X, v.X), deg = AngDeg(X, v.X);
        if (mm > worstMm) { worstMm = mm; }
        if (deg > worstDeg) { worstDeg = deg; }
        CHECK(mm <= 0.1);
        CHECK(deg <= 0.1);
        // CONTROL: the wrong axis must miss by > 1 deg (or > 1 mm) on every vector
        float W[12];
        dlvr::wm::Hold(v.P, (kWmAxis + 1) % 3, W);
        const double wa = AngDeg(W, v.X), wm = DistMm(W, v.X);
        const double wd = wa > wm ? wa : wm;
        if (wd < minWrong) { minWrong = wd; }
        CHECK(wd > 1.0);
        for (int j = 0; j < kWmPinCount; ++j) {
            float L[12];
            dlvr::wm::Finger(j, v.pinR[j], L);
            const double fd = AngDeg(L, v.pinL[j]), fm = DistMm(L, v.pinL[j]);
            if (fd > worstFDeg) { worstFDeg = fd; }
            if (fm > worstFMm) { worstFMm = fm; }
            CHECK(fd <= 0.1);
            CHECK(fm <= 0.1);
        }
    }
    static_assert(kWmVecCount == 13, "the 13 lid gun rows");
    std::printf("wieldmirror: %d vectors | hold worst %.4f mm %.4f deg | fingers worst %.4f deg %.4f mm | CONTROL wrong axis smallest miss "
                "%.3f\n", kWmVecCount, worstMm, worstDeg, worstFDeg, worstFMm, minWrong);
    std::printf("wieldmirror_test: %d failure(s)\n", g_fail);
    return g_fail;
}
