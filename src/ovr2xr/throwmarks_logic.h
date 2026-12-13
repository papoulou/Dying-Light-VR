// throwmarks_logic.h - the pure decisions of the Multithrow marks at depth (throwmarks.cpp). Plan docs/superpowers/plans/
// 2026-12-10-multithrow-marks-at-depth.md Task 1; trace docs/traces/20261210_1400_throw_marks_at_depth.md. No Windows / game includes;
// tested by tests/throwmarks_logic_test.cpp.
#pragma once

#include <cmath>

namespace dlvr {
namespace throwmarks {

// The game's RetainWarningBlink (OUR hud.xui :15880-15960, element I_ThrowTargetMarker): frames 1 -> 45, looping back to 1; scale
// 1 -> 1.4 (frame 15) -> 1; colour white -> 0xfff05f4b (frame 15) -> white. The timeline's frame rate is not read - 30 frames/s
// (the plan's first cut, Jay judges). Our material cannot tint (INV-767), so the colour becomes a swap: red while the game's blend
// toward red is >= 0.5 (frames 8 .. 30).
struct Blink { float scale; bool red; };

inline Blink BlinkAt(double secondsSinceBlinkStart)
{
    if (!std::isfinite(secondsSinceBlinkStart) || secondsSinceBlinkStart < 0.0) { return { 1.0f, false }; }
    const double f = 1.0 + std::fmod(secondsSinceBlinkStart * 30.0, 44.0);   // frame 1 .. < 45
    const double k = f <= 15.0 ? (f - 1.0) / 14.0 : 1.0 - (f - 15.0) / 30.0;   // 0 -> 1 (frame 15) -> 0
    return { static_cast<float>(1.0 + 0.4 * k), k >= 0.5 - 1e-9 };
}

// A constant APPARENT size: the quad's edge in metres so it spans sizeDeg at distM from the head (distance clamped to 0.3 m).
// 0 = do not show (bad size or distance).
inline float QuadSizeM(float distM, float sizeDeg)
{
    if (!std::isfinite(distM) || !std::isfinite(sizeDeg) || !(sizeDeg > 0.0f)) { return 0.0f; }
    const double d = distM < 0.3f ? 0.3 : static_cast<double>(distM);
    return static_cast<float>(2.0 * d * std::tan(static_cast<double>(sizeDeg) * 3.14159265358979323846 / 360.0));
}

// The quad's world matrix (row-major mtx34, translation at [3] / [7] / [11], as promptquad.cpp). The mesh cleansing_door_b: Y 0 -> 2.35
// (origin at the BOTTOM edge), Z 1.168 wide, normal +X. Local X -> toward the head (horizontal), Y up, scaled to a sizeM x sizeM
// square centred on the point. false (out untouched) when the head is straight above / below the point or sizeM is not > 0.
inline bool FacingMatrix(const float point[3], const float head[3], float sizeM, float out[12])
{
    if (!(sizeM > 0.0f) || !std::isfinite(sizeM)) { return false; }
    float fx = head[0] - point[0], fz = head[2] - point[2];
    const float len = std::sqrt(fx * fx + fz * fz);
    if (!(len >= 0.01f)) { return false; }
    fx /= len; fz /= len;
    const float sy = sizeM / 2.35f, sz = sizeM / 1.168f;
    const float m[12] = {
        fx, 0.0f, -fz * sz, point[0],
        0.0f, sy, 0.0f, point[1] - 0.5f * sizeM,
        fz, 0.0f, fx * sz, point[2],
    };
    for (int i = 0; i < 12; ++i) { out[i] = m[i]; }
    return true;
}

// The flat HUD element of a pool slot is hidden only while our quad is shown for THAT object - a mark is never left with neither.
inline bool ShouldHideFlat(const void* elemObj, const void* shownObj, bool shown)
{
    return shown && elemObj != nullptr && elemObj == shownObj;
}

}  // namespace throwmarks
}  // namespace dlvr
