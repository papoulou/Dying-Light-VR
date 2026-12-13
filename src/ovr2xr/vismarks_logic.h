// vismarks_logic.h - pure logic of the enemy visibility markers at depth (plan docs/superpowers/plans/2026-12-10-enemy-visibility-
// markers-at-depth.md Task 1; trace docs/traces/20261210_1820_enemy_visibility_markers_at_depth.md). Header-only, no game access;
// tests: src_beta/src/tests/vismarks_logic_test.cpp. The game's rules come from ENGINE_ARCHITECTURE HUD / UI -> "THE ENEMY VISIBILITY
// MARKER" (OUR gamedll 97046bba +590A80 / +590770, OUR hud.xui 16520-17135).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace dlvr {
namespace vismarks {

// The ring's image for progress p: the G_Progress timeline keys vis_ind_01..60 every 2 units (step), and +590A80 jumps it to
// NamedFrameTime("Spotted") = 118 x p -> frame = floor(59 p) + 1, clamped 1..60. NaN -> 1.
inline int RingFrame(float p)
{
    if (!(p == p)) {
        return 1;
    }
    const double f = std::floor(59.0 * (double)p) + 1.0;
    if (f < 1.0) {
        return 1;
    }
    if (f > 60.0) {
        return 60;
    }
    return (int)f;
}

// The skull's colour as the game set it (GetColor of child +56) -> 0 white, 1 red, 2 yellow (OUR gamedll +1BA8300 / 8310 / 8320,
// file values), within 0.05 per channel; anything else (or NaN) -> -1 (that marker stays flat).
inline int ColourIndex(const float rgb[3])
{
    static const float kTable[3][3] = {{1.0f, 1.0f, 1.0f}, {0.796f, 0.239f, 0.235f}, {0.922f, 0.906f, 0.478f}};
    for (int c = 0; c < 3; ++c) {
        bool ok = true;
        for (int i = 0; i < 3; ++i) {
            const float d = std::fabs(rgb[i] - kTable[c][i]);
            if (!(d <= 0.05f)) {   // NaN fails too
                ok = false;
                break;
            }
        }
        if (ok) {
            return c;
        }
    }
    return -1;
}

// One baked image + the quad scale it is drawn at (relative to the 44-px canvas at ui_vismark_size).
// kind 0 = ring frame + skull (dlvr_vis_r<FF>_<c>), 1 = skull alone (dlvr_vis_s_<c>), 2 = viral icon (dlvr_vis_viral).
struct Image {
    int kind;
    int frame;
    int colour;
    float scale;
};

// The image for what the game just decided: viral (flag 0x40) = the viral icon alone, scaled 1 + 0.5 x clamp(p, 0, 1) (+590A80);
// the ring shown = ring frame + skull (0.65, baked); the ring hidden = the skull alone - full size (1 / 0.65) in the spotted state 2,
// else 0.65 (scale 1). false = no image (unknown colour, or a viral marker while viral is unsupported).
inline bool PickImage(int state, bool ringShown, float p, int colour, bool viral, bool viralSupported, Image* out)
{
    if (viral) {
        if (!viralSupported) {
            return false;
        }
        float q = (p == p) ? p : 0.0f;
        q = q < 0.0f ? 0.0f : (q > 1.0f ? 1.0f : q);
        *out = Image{2, 0, -1, 1.0f + 0.5f * q};
        return true;
    }
    if (colour < 0 || colour > 2) {
        return false;
    }
    if (ringShown) {
        *out = Image{0, RingFrame(p), colour, 1.0f};
        return true;
    }
    *out = Image{1, 0, colour, state == 2 ? (float)(1.0 / 0.65) : 1.0f};
    return true;
}

enum class Why { Show, Stale, NotVisible, NoPoint, Clamped, NoImage, Viral, Degenerate, NotReady };

// Whether our quad pair shows a recorded marker. Order pinned by the tests: Stale, NotVisible, NoPoint, Clamped (the game's arrow
// is on - the flat edge marker stays, Jay's call), Viral, NoImage, NotReady, Degenerate, else Show.
inline Why ShowDecision(double ageS, bool visible, bool pointNonZero, bool arrowShown, bool imageOk, bool viral, bool viralSupported,
                        bool facingOk, bool quadsReady)
{
    if (!(ageS >= 0.0 && ageS <= 0.25)) {
        return Why::Stale;
    }
    if (!visible) {
        return Why::NotVisible;
    }
    if (!pointNonZero) {
        return Why::NoPoint;
    }
    if (arrowShown) {
        return Why::Clamped;
    }
    if (viral && !viralSupported) {
        return Why::Viral;
    }
    if (!imageOk) {
        return Why::NoImage;
    }
    if (!quadsReady) {
        return Why::NotReady;
    }
    if (!facingOk) {
        return Why::Degenerate;
    }
    return Why::Show;
}

// The texture / material base name of an image (Task 2 builds exactly these); "_dim" for the behind-only twin. Returns the length,
// or -1 when the image is not one Task 2 builds or cap is too short.
inline int ImageName(const Image& im, bool dim, char* out, int cap)
{
    static const char kCol[3] = {'w', 'r', 'y'};
    const char* sfx = dim ? "_dim" : "";
    int n = -1;
    if (cap <= 0 || !out) {
        return -1;
    }
    if (im.kind == 0 && im.frame >= 1 && im.frame <= 60 && im.colour >= 0 && im.colour <= 2) {
        n = std::snprintf(out, (size_t)cap, "dlvr_vis_r%02d_%c%s", im.frame, kCol[im.colour], sfx);
    } else if (im.kind == 1 && im.colour >= 0 && im.colour <= 2) {
        n = std::snprintf(out, (size_t)cap, "dlvr_vis_s_%c%s", kCol[im.colour], sfx);
    } else if (im.kind == 2) {
        n = std::snprintf(out, (size_t)cap, "dlvr_vis_viral%s", sfx);
    } else {
        out[0] = 0;
        return -1;
    }
    if (n < 0 || n >= cap) {
        out[0] = 0;
        return -1;
    }
    return n;
}

}  // namespace vismarks
}  // namespace dlvr
