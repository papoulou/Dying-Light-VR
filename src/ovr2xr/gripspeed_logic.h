// The grip throw's speed, pure (trace docs/traces/20261211_2010_grip_throw_forward_speed.md; fix list 6b). Jay "Game speed, forward only":
// a grip throw leaving below kForwardMaxDeg up flies at the game's own throw speed (the trigger throw's, read after its flight step) along
// the hand's direction; a steeper throw (thrown up to be caught) keeps the hand's speed. World frame Y up (grapplerope.cpp:670).
// Test: src_beta/src/tests/gripspeed_logic_test.cpp.
#pragma once

#include <cmath>

namespace dlvr {
namespace gripspeed {

constexpr float kForwardMaxDeg = 45.0f;

struct Out {
    float v[3];      // the velocity to set
    float elevDeg;   // the hand's direction above level (deg; 90 for a still hand)
    bool  forward;   // below kForwardMaxDeg
    bool  raised;    // v is the game's speed (forward and the game's speed read)
};

inline Out Apply(const float hv[3], float gameSpeed)
{
    Out o{ { hv[0], hv[1], hv[2] }, 90.0f, false, false };
    const float s = std::sqrt(hv[0] * hv[0] + hv[1] * hv[1] + hv[2] * hv[2]);
    if (!(s > 1e-6f) || !std::isfinite(s)) { return o; }   // a still (or unreadable) hand: nothing to aim
    float sn = hv[1] / s;
    sn = sn > 1.0f ? 1.0f : (sn < -1.0f ? -1.0f : sn);
    o.elevDeg = std::asin(sn) * 57.2957795f;
    o.forward = o.elevDeg < kForwardMaxDeg;
    if (o.forward && std::isfinite(gameSpeed) && gameSpeed > 0.0f) {
        const float k = gameSpeed / s;
        for (int i = 0; i < 3; ++i) { o.v[i] = hv[i] * k; }
        o.raised = true;
    }
    return o;
}

}  // namespace gripspeed
}  // namespace dlvr
