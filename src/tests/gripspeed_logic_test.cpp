// Standalone unit test for src_beta/src/ovr2xr/gripspeed_logic.h - NOT part of the DLL build (trace
// docs/traces/20261211_2010_grip_throw_forward_speed.md). Jay "Game speed, forward only": a grip throw leaving below 45 deg up flies at the
// game's own throw speed along the hand's direction; a steeper (catch) throw keeps the hand's speed. Cases = logged hand vectors
// (RUN F5B1 / F5B2 GRIP FLIGHT lines). Exit = failures.
#include "gripspeed_logic.h"

#include <cmath>
#include <cstdio>

using namespace dlvr::gripspeed;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

static double Len(const float v[3]) { return std::sqrt(double(v[0]) * v[0] + double(v[1]) * v[1] + double(v[2]) * v[2]); }
static double Cos(const float a[3], const float b[3])
{
    return (double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2]) / (Len(a) * Len(b));
}

constexpr float kGame = 12.5f;

int main()
{
    {   // F5B1 #25 forward (8 deg up): raised to the game's speed, same direction
        const float hv[3] = { -4.517f, 0.705f, 2.294f };
        const Out o = Apply(hv, kGame);
        CHECK(o.forward && o.raised);
        CHECK(std::fabs(Len(o.v) - 12.5) < 1e-3);
        CHECK(Cos(o.v, hv) > 0.99999);
    }
    {   // F5B2 #10 forward and DOWN (-15 deg): forward too
        const float hv[3] = { -0.882f, -1.175f, -4.453f };
        const Out o = Apply(hv, kGame);
        CHECK(o.forward && o.raised && o.elevDeg < 0.0f);
        CHECK(std::fabs(Len(o.v) - 12.5) < 1e-3);
    }
    {   // F5B1 #26 the fastest forward hand (7.95): still the game's speed
        const float hv[3] = { 7.598f, -1.216f, 2.005f };
        CHECK(std::fabs(Len(Apply(hv, kGame).v) - 12.5) < 1e-3);
    }
    {   // NEGATIVE: F5B2 #1 a catch throw (~82 deg up): the hand's speed, untouched
        const float hv[3] = { 0.303f, 3.427f, -0.450f };
        const Out o = Apply(hv, kGame);
        CHECK(!o.forward && !o.raised);
        CHECK(o.v[0] == hv[0] && o.v[1] == hv[1] && o.v[2] == hv[2]);
        CHECK(o.elevDeg > 75.0f);
    }
    {   // the 45 deg edge: 44 forward, 46 not
        const float r44 = 44.0f * 3.14159265f / 180.0f, r46 = 46.0f * 3.14159265f / 180.0f;
        const float a[3] = { 3.0f * std::cos(r44), 3.0f * std::sin(r44), 0.0f };
        const float b[3] = { 3.0f * std::cos(r46), 3.0f * std::sin(r46), 0.0f };
        CHECK(Apply(a, kGame).raised);
        CHECK(!Apply(b, kGame).raised);
    }
    {   // the game's speed not read (0) or not finite: the hand's speed
        const float hv[3] = { -4.517f, 0.705f, 2.294f };
        CHECK(!Apply(hv, 0.0f).raised);
        CHECK(!Apply(hv, std::nanf("")).raised);
        CHECK(std::fabs(Len(Apply(hv, 0.0f).v) - Len(hv)) < 1e-6);
    }
    {   // a still hand: nothing to scale
        const float hv[3] = { 0.0f, 0.0f, 0.0f };
        const Out o = Apply(hv, kGame);
        CHECK(!o.raised && o.v[0] == 0.0f && o.v[1] == 0.0f && o.v[2] == 0.0f);
    }
    std::printf("gripspeed_logic: %d failure(s)\n", g_fail);
    return g_fail;
}
