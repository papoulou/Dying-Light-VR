// throwmarks_logic_test.cpp - unit tests for throwmarks_logic.h (plan docs/superpowers/plans/2026-12-10-multithrow-marks-at-depth.md
// Task 1; trace docs/traces/20261210_1400_throw_marks_at_depth.md). Standalone: cl /nologo /EHsc /W4 /std:c++17 /I <tree>\src\ovr2xr
// throwmarks_logic_test.cpp. Prints "throwmarks_logic_test: N failure(s)" and exits N. Times and angles in double (memory
// test-angles-in-double). Each deliberate-miss check asks for a WRONG value and passes only if the function's answer differs from it.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "throwmarks_logic.h"

namespace tm = dlvr::throwmarks;

static int g_fail = 0;
static void Check(bool ok, const char* what)
{
    if (!ok) { ++g_fail; std::printf("FAIL: %s\n", what); }
}
static bool Near(double a, double b, double tol = 1e-4) { return std::fabs(a - b) <= tol; }

// (1) BlinkAt: the game's RetainWarningBlink timeline (hud.xui :15880-15960) at 30 frames/s - frame 1 scale 1 white, frame 15 scale
// 1.4 red, frame 45 scale 1 white, loop 45 -> 1 (44 frames). Red = the colour blend >= 0.5 = frames 8 .. 30.
static void TestBlinkAt()
{
    const tm::Blink b0 = tm::BlinkAt(0.0);
    Check(Near(b0.scale, 1.0) && !b0.red, "BlinkAt(0) = {1.0, white}");
    const tm::Blink bPeak = tm::BlinkAt(14.0 / 30.0);
    Check(Near(bPeak.scale, 1.4) && bPeak.red, "BlinkAt(frame 15) = {1.4, red}");
    const tm::Blink bUp = tm::BlinkAt(7.0 / 30.0);
    Check(Near(bUp.scale, 1.2) && bUp.red, "BlinkAt(frame 8) = {1.2, red} (blend exactly 0.5)");
    Check(!tm::BlinkAt(6.9 / 30.0).red, "BlinkAt(just before frame 8) is white");
    const tm::Blink bDown = tm::BlinkAt(29.0 / 30.0);
    Check(Near(bDown.scale, 1.2) && bDown.red, "BlinkAt(frame 30) = {1.2, red} (blend exactly 0.5)");
    Check(!tm::BlinkAt(29.1 / 30.0).red, "BlinkAt(just after frame 30) is white");
    const tm::Blink bLoop = tm::BlinkAt(44.0 / 30.0);
    Check(Near(bLoop.scale, 1.0) && !bLoop.red, "BlinkAt(44 frames) loops to frame 1 = {1.0, white}");
    const tm::Blink bNeg = tm::BlinkAt(-1.0);
    Check(Near(bNeg.scale, 1.0) && !bNeg.red, "BlinkAt(negative) = {1.0, white}");
    const tm::Blink bNan = tm::BlinkAt(std::nan(""));
    Check(Near(bNan.scale, 1.0) && !bNan.red, "BlinkAt(NaN) = {1.0, white}");
    Check(!Near(bPeak.scale, 1.0), "BlinkAt deliberate miss (the peak is not 1.0)");
}

// (2) QuadSizeM: constant apparent size = 2 x max(dist, 0.3) x tan(deg / 2)
static void TestQuadSizeM()
{
    Check(Near(tm::QuadSizeM(10.0f, 1.8f), 0.31418), "QuadSizeM(10 m, 1.8 deg) = 0.31418 m");
    Check(Near(tm::QuadSizeM(0.1f, 1.8f), 0.0094255, 1e-6), "QuadSizeM(0.1 m) clamps the distance to 0.3 m");
    Check(tm::QuadSizeM(10.0f, 0.0f) == 0.0f, "QuadSizeM(deg 0) = 0");
    Check(tm::QuadSizeM(10.0f, -2.0f) == 0.0f, "QuadSizeM(deg < 0) = 0");
    Check(tm::QuadSizeM(10.0f, std::nanf("")) == 0.0f, "QuadSizeM(deg NaN) = 0");
    Check(tm::QuadSizeM(std::nanf(""), 1.8f) == 0.0f, "QuadSizeM(dist NaN) = 0");
    Check(!Near(tm::QuadSizeM(20.0f, 1.8f), 0.31418), "QuadSizeM deliberate miss (20 m is not the 10 m size)");
}

// (3) FacingMatrix: mesh cleansing_door_b (Y 0 -> 2.35 from the bottom, Z 1.168 wide, normal +X) turned to face the head about the
// vertical, scaled to a sizeM x sizeM square, its centre on the point
static void TestFacingMatrix()
{
    const float p[3] = { 0.0f, 1.0f, 0.0f };
    const float h[3] = { 0.0f, 1.0f, 5.0f };
    float m[12] = {};
    Check(tm::FacingMatrix(p, h, 0.5f, m), "FacingMatrix(head at +Z 5 m) succeeds");
    const double want[12] = { 0.0, 0.0, -0.5 / 1.168, 0.0,  0.0, 0.5 / 2.35, 0.0, 0.75,  1.0, 0.0, 0.0, 0.0 };
    bool all = true;
    for (int i = 0; i < 12; ++i) { if (!Near(m[i], want[i])) { all = false; std::printf("  m[%d] = %.6f, want %.6f\n", i, m[i], want[i]); } }
    Check(all, "FacingMatrix(head at +Z) rows = {0,0,-sz,0} {0,sy,0,0.75} {1,0,0,0}");

    const float hx[3] = { 3.0f, 2.0f, 0.0f };
    float mx[12] = {};
    Check(tm::FacingMatrix(p, hx, 0.5f, mx) && Near(mx[0], 1.0) && Near(mx[8], 0.0) && Near(mx[10], 0.5 / 1.168) &&
              Near(mx[2], 0.0), "FacingMatrix(head at +X, higher) faces +X about the vertical only");

    float keep[12];
    for (int i = 0; i < 12; ++i) { keep[i] = 7.0f; }
    const float above[3] = { 0.0f, 3.0f, 0.0f };
    Check(!tm::FacingMatrix(p, above, 0.5f, keep), "FacingMatrix(head straight above) refuses");
    bool untouched = true;
    for (int i = 0; i < 12; ++i) { if (keep[i] != 7.0f) { untouched = false; } }
    Check(untouched, "FacingMatrix refusal leaves out untouched");
    Check(!tm::FacingMatrix(p, h, 0.0f, keep), "FacingMatrix(size 0) refuses");
    Check(!Near(m[7], 1.0), "FacingMatrix deliberate miss (the bottom edge sits half a size below the point, not at it)");
}

// (4) ShouldHideFlat: the flat element is hidden only while our quad shows THAT object
static void TestShouldHideFlat()
{
    int a = 0, b = 0;
    Check(tm::ShouldHideFlat(&a, &a, true), "ShouldHideFlat(same object, shown) = true");
    Check(!tm::ShouldHideFlat(&a, &b, true), "ShouldHideFlat(other object) = false");
    Check(!tm::ShouldHideFlat(&a, &a, false), "ShouldHideFlat(not shown) = false");
    Check(!tm::ShouldHideFlat(nullptr, nullptr, true), "ShouldHideFlat(no object) = false");
}

int main()
{
    TestBlinkAt();
    TestQuadSizeM();
    TestFacingMatrix();
    TestShouldHideFlat();
    std::printf("throwmarks_logic_test: %d failure(s)\n", g_fail);
    return g_fail;
}
