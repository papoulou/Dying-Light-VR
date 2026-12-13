// trace 20261210_2050 (Jay: "Yes, go ahead"): on the game's own pipe / pole the right stick turns the VIEW only.
// Pure logic - no game access, no Windows, no logging - so src_beta/src/tests/poleview_logic_test.cpp compiles it on its own.
// boneblend.cpp's camyaw::poleview owns everything with side effects.
#pragma once

#include <cmath>

namespace dlvr {
namespace poleview {

// The stock pole's own turn numbers (OUR gamedll +D3BBA0, ENGINE_ARCHITECTURE §4d): |input| under 0.30 = nothing, else input x 90 deg/s.
constexpr float kDeadZone  = 0.30f;
constexpr float kRateDegS  = 90.0f;
// A player-update dt outside (0, kMaxDtS) is not a real frame step (a load, a pause, a NaN): it turns nothing.
constexpr float kMaxDtS    = 0.25f;

inline float SafeDt(float dt)
{
    return (std::isfinite(dt) && dt > 0.0f && dt < kMaxDtS) ? dt : 0.0f;
}

// Degrees to add to the view this update for right stick X = x (+ = right, snap turn's sign). Non-finite x = nothing.
inline float StickDeg(float x, float dt)
{
    if (!std::isfinite(x)) { return 0.0f; }
    if (x > 1.0f) { x = 1.0f; }
    if (x < -1.0f) { x = -1.0f; }
    const float ax = x < 0.0f ? -x : x;
    if (ax < kDeadZone) { return 0.0f; }
    return x * kRateDegS * SafeDt(dt);
}

}  // namespace poleview
}  // namespace dlvr
