// trace 20261210_2050: poleview_logic.h - the right stick's view turn on the game's own pipe / pole. No game access.
#include "poleview_logic.h"

#include <cmath>
#include <cstdio>
#include <limits>

using namespace dlvr::poleview;
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x); } } while (0)
static bool Near(float a, float b, float e = 0.0001f) { return std::fabs(a - b) <= e; }

static void dead_zone()
{
    CHECK(StickDeg(0.0f, 0.01f) == 0.0f);
    CHECK(StickDeg(0.29f, 0.01f) == 0.0f);
    CHECK(StickDeg(-0.29f, 0.01f) == 0.0f);
    CHECK(StickDeg(0.30f, 0.01f) != 0.0f);   // the stock test is >= 0.30
    CHECK(StickDeg(-0.30f, 0.01f) != 0.0f);
}

static void rate_and_sign()
{
    CHECK(Near(StickDeg(1.0f, 0.01f), 0.9f));      // 90 deg/s x 10 ms
    CHECK(Near(StickDeg(-1.0f, 0.01f), -0.9f));    // left = negative (snap's sign: + = right)
    CHECK(Near(StickDeg(0.5f, 0.02f), 0.9f));
    CHECK(Near(StickDeg(2.0f, 0.01f), 0.9f));      // clamped to full stick
    CHECK(Near(StickDeg(-3.0f, 0.01f), -0.9f));
    // one second of full stick at 144 Hz = 90 deg
    float sum = 0.0f;
    for (int i = 0; i < 144; ++i) { sum += StickDeg(1.0f, 1.0f / 144.0f); }
    CHECK(Near(sum, 90.0f, 0.01f));
}

static void bad_input()
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    CHECK(StickDeg(nan, 0.01f) == 0.0f);
    CHECK(StickDeg(inf, 0.01f) == 0.0f);
    CHECK(StickDeg(1.0f, nan) == 0.0f);
    CHECK(StickDeg(1.0f, 0.0f) == 0.0f);
    CHECK(StickDeg(1.0f, -0.01f) == 0.0f);
    CHECK(StickDeg(1.0f, 0.25f) == 0.0f);   // a load / pause step turns nothing
    CHECK(StickDeg(1.0f, 0.2499f) != 0.0f);
    CHECK(SafeDt(inf) == 0.0f);
    CHECK(Near(SafeDt(0.016f), 0.016f));
}

int main()
{
    dead_zone();
    rate_and_sign();
    bad_input();
    std::printf("poleview_logic_test: %d check(s), %d failure(s)\n", checks, failures);
    return failures;
}
