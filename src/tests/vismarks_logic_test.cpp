// vismarks_logic_test.cpp - standalone tests for vismarks_logic.h (plan docs/superpowers/plans/2026-12-10-enemy-visibility-markers-
// at-depth.md Task 1; trace docs/traces/20261210_1820_enemy_visibility_markers_at_depth.md). Compile with cl (memory
// unit-tests-compile-with-cl):
//   cl /nologo /EHsc /W4 /std:c++17 /I "<tree>\src\ovr2xr" "<tree>\src\tests\vismarks_logic_test.cpp" /Fe:vismarks_logic_test.exe
// Prints "vismarks_logic: N failure(s)" and exits N.
#include "vismarks_logic.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

int g_fail = 0;

void Check(bool ok, const char* what)
{
    if (!ok) {
        ++g_fail;
        std::printf("FAIL: %s\n", what);
    }
}

bool Near(double a, double b) { return std::fabs(a - b) < 1e-4; }

bool NameIs(const dlvr::vismarks::Image& im, bool dim, const char* want)
{
    char buf[64] = {};
    const int n = dlvr::vismarks::ImageName(im, dim, buf, (int)sizeof buf);
    return n == (int)std::strlen(want) && std::strcmp(buf, want) == 0;
}

}  // namespace

int main()
{
    using namespace dlvr::vismarks;

    // RingFrame(p) = clamp(floor(59 p) + 1, 1, 60): the G_Progress timeline keys a frame every 2 units (step), the game jumps to 118 p
    Check(RingFrame(0.0f) == 1, "RingFrame: 0 -> frame 1");
    Check(RingFrame(1.0f) == 60, "RingFrame: 1 -> frame 60");
    Check(RingFrame(0.5f) == 30, "RingFrame: 0.5 -> frame 30");
    Check(RingFrame(0.99f) == 59, "RingFrame: 0.99 -> frame 59");
    Check(RingFrame(1.5f) == 60, "RingFrame: above 1 clamps to 60");
    Check(RingFrame(-0.2f) == 1, "RingFrame: below 0 clamps to 1");
    Check(RingFrame(NAN) == 1, "RingFrame: NaN -> frame 1");

    // ColourIndex: the skull's three colours (OUR gamedll +1BA8300 / 8310 / 8320), within 0.05 per channel
    const float white[3] = {1.0f, 1.0f, 1.0f};
    const float red[3] = {0.796f, 0.239f, 0.235f};
    const float yellow[3] = {0.922f, 0.906f, 0.478f};
    const float redNear[3] = {0.83f, 0.239f, 0.235f};
    const float redFar[3] = {0.86f, 0.239f, 0.235f};
    const float blue[3] = {0.0f, 0.0f, 1.0f};
    const float bad[3] = {NAN, 1.0f, 1.0f};
    Check(ColourIndex(white) == 0, "ColourIndex: white -> 0");
    Check(ColourIndex(red) == 1, "ColourIndex: red -> 1");
    Check(ColourIndex(yellow) == 2, "ColourIndex: yellow -> 2");
    Check(ColourIndex(redNear) == 1, "ColourIndex: red within 0.05 -> 1");
    Check(ColourIndex(redFar) == -1, "ColourIndex: red off by 0.064 -> -1");
    Check(ColourIndex(blue) == -1, "ColourIndex: unknown colour -> -1");
    Check(ColourIndex(bad) == -1, "ColourIndex: NaN -> -1");

    // PickImage(state, ringShown, p, colour, viral, viralSupported, out)
    Image im{};
    Check(PickImage(1, true, 0.5f, 0, false, true, &im) && im.kind == 0 && im.frame == 30 && im.colour == 0 && Near(im.scale, 1.0),
          "PickImage: ring shown -> ring+skull, frame 30, white, scale 1");
    Check(PickImage(2, false, 1.0f, 1, false, true, &im) && im.kind == 1 && im.colour == 1 && Near(im.scale, 1.0 / 0.65),
          "PickImage: spotted -> skull alone, full size (1/0.65)");
    Check(PickImage(0, false, 0.3f, 2, false, true, &im) && im.kind == 1 && im.colour == 2 && Near(im.scale, 1.0),
          "PickImage: ring hidden, not spotted -> skull alone at 0.65 (scale 1)");
    Check(!PickImage(1, true, 0.5f, -1, false, true, &im), "PickImage: unknown colour -> no image");
    Check(!PickImage(1, true, 0.5f, 0, true, false, &im), "PickImage: viral, unsupported -> no image");
    Check(PickImage(1, false, 0.5f, -1, true, true, &im) && im.kind == 2 && Near(im.scale, 1.25),
          "PickImage: viral -> viral icon, scale 1 + 0.5 p (colour not needed)");
    Check(PickImage(1, false, 3.0f, -1, true, true, &im) && im.kind == 2 && Near(im.scale, 1.5), "PickImage: viral scale clamps p to 1");

    // ShowDecision(ageS, visible, pointNonZero, arrowShown, imageOk, viral, viralSupported, facingOk, quadsReady)
    Check(ShowDecision(0.0, true, true, false, true, false, true, true, true) == Why::Show, "ShowDecision: all good -> Show");
    Check(ShowDecision(0.3, true, true, false, true, false, true, true, true) == Why::Stale, "ShowDecision: age 0.3 -> Stale");
    Check(ShowDecision(-1.0, true, true, false, true, false, true, true, true) == Why::Stale, "ShowDecision: age < 0 -> Stale");
    Check(ShowDecision(0.0, false, true, false, true, false, true, true, true) == Why::NotVisible, "ShowDecision: not visible");
    Check(ShowDecision(0.0, true, false, false, true, false, true, true, true) == Why::NoPoint, "ShowDecision: no point");
    Check(ShowDecision(0.0, true, true, true, true, false, true, true, true) == Why::Clamped, "ShowDecision: arrow shown -> Clamped");
    Check(ShowDecision(0.0, true, true, false, true, true, false, true, true) == Why::Viral, "ShowDecision: viral unsupported -> Viral");
    Check(ShowDecision(0.0, true, true, false, false, false, true, true, true) == Why::NoImage, "ShowDecision: no image -> NoImage");
    Check(ShowDecision(0.0, true, true, false, true, false, true, true, false) == Why::NotReady, "ShowDecision: quads not ready");
    Check(ShowDecision(0.0, true, true, false, true, false, true, false, true) == Why::Degenerate, "ShowDecision: facing -> Degenerate");
    Check(ShowDecision(0.3, true, true, true, true, false, true, true, true) == Why::Stale, "ShowDecision: Stale before Clamped");
    Check(ShowDecision(0.0, true, true, true, false, false, true, true, true) == Why::Clamped, "ShowDecision: Clamped before NoImage");

    // ImageName: the names Task 2 builds
    Image r7{0, 7, 1, 1.0f};
    Image sy{1, 0, 2, 1.0f};
    Image vi{2, 0, -1, 1.0f};
    Check(NameIs(r7, false, "dlvr_vis_r07_r"), "ImageName: ring frame 7 red -> dlvr_vis_r07_r");
    Check(NameIs(sy, true, "dlvr_vis_s_y_dim"), "ImageName: skull yellow dim -> dlvr_vis_s_y_dim");
    Check(NameIs(vi, false, "dlvr_vis_viral"), "ImageName: viral -> dlvr_vis_viral");
    char tiny[5] = {};
    Check(ImageName(r7, false, tiny, (int)sizeof tiny) == -1, "ImageName: short buffer -> -1");
    Image badFrame{0, 61, 0, 1.0f};
    char buf[64] = {};
    Check(ImageName(badFrame, false, buf, (int)sizeof buf) == -1, "ImageName: frame 61 -> -1");

    std::printf("vismarks_logic: %d failure(s)\n", g_fail);
    return g_fail;
}
