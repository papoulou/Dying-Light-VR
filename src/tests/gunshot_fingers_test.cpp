// gunshot_fingers_test - the per-shot hand of a revolver wielded LEFT (trace docs/traces/20261213_1610_left_revolver_shot.md)
#include "gunshot_fingers.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace dlvr {
#include "gun_family_fingers.inc"
}

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace dlvr;

static float Deg(const float a[9], const float b[9])
{
    float R[9];
    for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) { R[3 * i + j] = a[i] * b[j] + a[3 + i] * b[3 + j] + a[6 + i] * b[6 + j]; } }
    const float x = R[7] - R[5], y = R[2] - R[6], z = R[3] - R[1];
    return std::atan2(std::sqrt(x * x + y * y + z * z), R[0] + R[4] + R[8] - 1.0f) * 57.2957795f;
}

int main()
{
    CHECK(std::strcmp(kGunFamName[kGunShotFam[0]], "Walker") == 0);
    CHECK(std::strcmp(kGunFamName[kGunShotFam[1]], "Sixshooter") == 0);
    CHECK(std::strcmp(kGunFamName[kGunShotFam[2]], "Schofield") == 0);
    int withClip = 0;
    for (int f = 0; f < kGunFamCount; ++f) { withClip += gunshot::ShotOfFam(f) >= 0 ? 1 : 0; }
    CHECK(withClip == 3 && gunshot::ShotOfFam(-1) < 0 && gunshot::ShotOfFam(kGunFamCount) < 0 && gunshot::ShotOfFam(0) < 0);   // a Beretta keeps its fixed hold
    for (int s = 0; s < kGunShotCount; ++s) {
        const int fam = kGunShotFam[s], n = kGunShotFrames[s];
        const float len = static_cast<float>(n - 1) / kGunShotFps;
        float R[9], T[3];
        // OutsideTheShot: before it, after it, a broken clock - the caller's own pose stands
        CHECK(!gunshot::Pin(s, 0, -0.01f, kGunFamPin[fam][0], kGunFamPinT[fam][0], R, T));
        CHECK(!gunshot::Pin(s, 0, len + 0.001f, kGunFamPin[fam][0], kGunFamPinT[fam][0], R, T));
        CHECK(!gunshot::Pin(s, 0, std::nanf(""), kGunFamPin[fam][0], kGunFamPinT[fam][0], R, T));
        CHECK(!gunshot::Pin(-1, 0, 0.1f, kGunFamPin[fam][0], kGunFamPinT[fam][0], R, T) && !gunshot::Pin(s, 17, 0.1f, kGunFamPin[fam][0], kGunFamPinT[fam][0], R, T));
        float startEnd = 0.0f, jump = 0.0f, ortho = 0.0f, thumb = 0.0f, thumbAt = 0.0f, mm = 0.0f;
        for (int j = 0; j < 17; ++j) {
            const float* G = kGunFamPin[fam][j];
            const float* Gt = kGunFamPinT[fam][j];
            float prev[9];
            std::memcpy(prev, G, sizeof(prev));
            for (float t = 0.0f; t <= len; t += 1.0f / 240.0f) {   // 4 samples a frame: no step the eye could see
                CHECK(gunshot::Pin(s, j, t, G, Gt, R, T));
                jump = std::fmax(jump, Deg(prev, R));
                std::memcpy(prev, R, sizeof(prev));
                for (int a = 0; a < 3; ++a) {
                    for (int b = 0; b < 3; ++b) {
                        const float d = R[a] * R[b] + R[3 + a] * R[3 + b] + R[6 + a] * R[6 + b] - (a == b ? 1.0f : 0.0f);
                        ortho = std::fmax(ortho, std::fabs(d));
                    }
                    mm = std::fmax(mm, std::fabs(T[a] - Gt[a]) * 1000.0f);
                }
                if (j == 1 && Deg(G, R) > thumb) { thumb = Deg(G, R); thumbAt = t * kGunShotFps; }
            }
            // StartsAndEndsOnTheHold: exactly the fixed grip at 0 and at the end
            CHECK(gunshot::Pin(s, j, 0.0f, G, Gt, R, T));
            startEnd = std::fmax(startEnd, Deg(G, R));
            CHECK(gunshot::Pin(s, j, len, G, Gt, R, T));
            startEnd = std::fmax(startEnd, Deg(G, R));
            // OnTheClip: in the middle, on a whole frame, it is the clip's own pin
            const int k = n / 2;
            CHECK(gunshot::Pin(s, j, static_cast<float>(k) / kGunShotFps, G, Gt, R, T));
            const float* q = kGunShotPin[kGunShotStart[s] + k][j];
            float M[9];
            gunshot::QuatToMat(q, M);
            CHECK(Deg(M, R) < 0.2f && std::fabs(T[0] - q[4]) + std::fabs(T[1] - q[5]) + std::fabs(T[2] - q[6]) < 1e-4f);
        }
        std::printf("%-11s %.2f s | at the ends %.3f deg off the hold | biggest step %.1f deg in 1/240 s | thumb base to %.0f deg at frame %.0f | pins move %.1f mm | ortho %.1e\n",
                    kGunFamName[fam], len, startEnd, jump, thumb, thumbAt, mm, ortho);
        CHECK(startEnd < 0.05f);
        CHECK(jump < 9.0f);
        CHECK(thumb > 30.0f && thumbAt > 20.0f);
        CHECK(ortho < 1e-3f);
    }
    std::printf("gunshot_fingers_test: %d failure(s)\n", g_fail);
    return g_fail ? 1 : 0;
}
