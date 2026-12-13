// Standalone unit test for src_beta/src/ovr2xr/weaponoffset_logic.h - NOT part of the DLL build.
// Trace docs/traces/20261209_1048_weapon_grip_offset.md; plan docs/superpowers/plans/2026-12-09-per-weapon-grip-offset.md Task 1.
// + the six angles (trace docs/traces/20261209_1125_weapon_grip_rotation.md).
// Exit code = number of failures.
#include "weaponoffset_logic.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

using namespace weaponoffset;

static bool KeyIs(const char* mesh, const char* want)
{
    char out[kModelMax] = {};
    return ModelKey(mesh, out, sizeof(out)) && std::strcmp(out, want) == 0;
}

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

static void TestModelKey()
{
    // runtime forms seen in the archived run logs (stage BEFORE _hq)
    CHECK(KeyIs("wn_long_knife_b_dm_a_hq.msh", "wn_long_knife_b"));
    CHECK(KeyIs("wn_long_knife_b_hq.msh", "wn_long_knife_b"));
    CHECK(KeyIs("wn_long_knife_b_dm_b_hq.msh", "wn_long_knife_b"));
    CHECK(KeyIs("wn_meat_hook_a", "wn_meat_hook_a"));
    CHECK(KeyIs("wn_meat_hook_a.msh", "wn_meat_hook_a"));
    // stage AFTER _hq (the 2020 scripts' one odd item) - needs the REPEATED strip
    CHECK(KeyIs("wn_pipe_intro_hq_dm_b.msh", "wn_pipe_intro"));
    // case folded
    CHECK(KeyIs("WN_Axe_A_DM_A.MSH", "wn_axe_a"));
    // an attachment variant is its own model
    CHECK(KeyIs("wn_rifle_b_reddot_hq.msh", "wn_rifle_b_reddot"));
    // _ho too
    CHECK(KeyIs("gas_cylinder_b_ho.msh", "gas_cylinder_b"));
    // the Hellraid alias (tools/weapon_model_key_check.py, 55 paks): worn stages -> the clean model
    CHECK(KeyIs("wn_long_sword_a_hellraid_dm_a.msh", "wn_long_sword_a"));
    CHECK(KeyIs("wn_long_sword_a_hellraid_dm_b_hq.msh", "wn_long_sword_a"));
    CHECK(KeyIs("wn_long_sword_a_hq.msh", "wn_long_sword_a"));
    // a name that is only a suffix keys to nothing
    char out[kModelMax] = {};
    CHECK(!ModelKey("_hq.msh", out, sizeof(out)));
    // null / empty / no room
    CHECK(!ModelKey(nullptr, out, sizeof(out)));
    CHECK(!ModelKey("", out, sizeof(out)));
    std::string longName(200, 'a');
    CHECK(!ModelKey(longName.c_str(), out, sizeof(out)));
    CHECK(out[0] == 0);   // a refusal leaves an empty key, never a truncated one
    CHECK(!ModelKey("wn_axe_a", out, 0));
}

static void TestParseLine()
{
    Rec r{};
    char why[128] = {};
    CHECK(ParseLine("wn_axe_a 1 2 3 -1 -2 -3", r, why, sizeof(why)) == LineResult::Ok);
    CHECK(std::strcmp(r.model, "wn_axe_a") == 0);
    CHECK(Near(r.v[0], 1) && Near(r.v[1], 2) && Near(r.v[2], 3) && Near(r.v[3], -1) && Near(r.v[4], -2) && Near(r.v[5], -3));
    CHECK(ParseLine("  wn_axe_a\t0.5 0 0 0 0 0  ", r, why, sizeof(why)) == LineResult::Ok);
    CHECK(Near(r.v[0], 0.5f));
    CHECK(ParseLine("# a comment", r, why, sizeof(why)) == LineResult::Blank);
    CHECK(ParseLine("", r, why, sizeof(why)) == LineResult::Blank);
    CHECK(ParseLine("   \r\n", r, why, sizeof(why)) == LineResult::Blank);
    // a position-only line (the 6e743779 format, Jay's file) -> Ok, the six angles 0
    CHECK(ParseLine("wn_scythe_a 0.0 0.0 0.0 0.0 0.0 0.0", r, why, sizeof(why)) == LineResult::Ok);
    for (int i = 6; i < kValues; ++i) { CHECK(r.v[i] == 0.0f); }
    // twelve values: six positions (cm) then six angles (deg: R bend A, R bend B, R twist, L bend A, L bend B, L twist)
    CHECK(ParseLine("wn_axe_a 1 2 3 -1 -2 -3 10 -20 30 -40 50 -60", r, why, sizeof(why)) == LineResult::Ok);
    CHECK(Near(r.v[0], 1) && Near(r.v[5], -3));
    CHECK(Near(r.v[6], 10) && Near(r.v[7], -20) && Near(r.v[8], 30) && Near(r.v[9], -40) && Near(r.v[10], 50) && Near(r.v[11], -60));
    // angles clamp at 90, positions still at 10
    why[0] = 0;
    CHECK(ParseLine("wn_axe_a 12 0 0 0 0 0 100 -95 0 0 0 45", r, why, sizeof(why)) == LineResult::Clamped);
    CHECK(Near(r.v[0], 10.0f) && Near(r.v[6], 90.0f) && Near(r.v[7], -90.0f) && Near(r.v[11], 45.0f));
    CHECK(why[0] != 0);
    // an angle of 45 is NOT clamped to the cm limit
    CHECK(ParseLine("wn_axe_a 0 0 0 0 0 0 45 0 0 0 0 0", r, why, sizeof(why)) == LineResult::Ok);
    CHECK(Near(r.v[6], 45.0f));
    // 13 values / 9 values -> refused by name
    why[0] = 0;
    CHECK(ParseLine("wn_axe_a 1 2 3 4 5 6 7 8 9 10 11 12 13", r, why, sizeof(why)) == LineResult::Refused);
    CHECK(std::strstr(why, "6 or 12 values") != nullptr);
    CHECK(ParseLine("wn_axe_a 1 2 3 4 5 6 7 8 9", r, why, sizeof(why)) == LineResult::Refused);
    why[0] = 0;
    CHECK(ParseLine("wn_axe_a 1 2 3 4 5", r, why, sizeof(why)) == LineResult::Refused);
    CHECK(std::strstr(why, "6 or 12 values") != nullptr);
    why[0] = 0;
    CHECK(ParseLine("wn_axe_a 1 2 x 4 5 6", r, why, sizeof(why)) == LineResult::Refused);
    CHECK(why[0] != 0);
    CHECK(ParseLine("wn_axe_a 1 2 3 4 5 6 7", r, why, sizeof(why)) == LineResult::Refused);
    why[0] = 0;
    CHECK(ParseLine("wn_axe_a 25 0 0 0 0 -11", r, why, sizeof(why)) == LineResult::Clamped);
    CHECK(Near(r.v[0], 10.0f) && Near(r.v[5], -10.0f));
    CHECK(why[0] != 0);
    // the model is keyed on read, so a hand-typed stage name lands on the model's record
    CHECK(ParseLine("WN_Axe_A_dm_a_hq.msh 1 0 0 0 0 0", r, why, sizeof(why)) == LineResult::Ok);
    CHECK(std::strcmp(r.model, "wn_axe_a") == 0);
    CHECK(ParseLine("wn_axe_a nan 0 0 0 0 0", r, why, sizeof(why)) == LineResult::Refused);
}

static void TestZeroAndSnap()
{
    // Jay's run 2026-12-09: a value stepped 0.2 up and back down kept ~1e-7 and was written as a line of zeros
    Rec r{};
    r.v[0] = -1.19209e-07f; r.v[2] = 4.62532e-05f; r.v[7] = -4.76837e-07f;
    CHECK(AllZero(r));
    r.v[8] = 0.05f;
    CHECK(!AllZero(r));
    r.v[8] = -0.06f;
    CHECK(!AllZero(r));
    CHECK(Snap01(0.19999999f) == Snap01(0.2f));
    CHECK(Near(Snap01(0.19999999f), 0.2f));
    CHECK(Near(Snap01(-3.04f), -3.0f));
    CHECK(Near(Snap01(12.35f), 12.4f) || Near(Snap01(12.35f), 12.3f));
    CHECK(Snap01(-1.19209e-07f) == 0.0f && !std::signbit(Snap01(-1.19209e-07f)));   // never "-0.0" in the file
    CHECK(Snap01(0.0f) == 0.0f);
}

static void TestSerialize()
{
    Rec recs[4] = {};
    strcpy_s(recs[0].model, "wn_axe_a");
    recs[0].v[0] = 1.5f; recs[0].v[5] = -2.0f; recs[0].v[6] = 15.0f; recs[0].v[11] = -7.5f;
    strcpy_s(recs[1].model, "wn_zero_a");   // all zero: not written
    strcpy_s(recs[2].model, "wn_long_knife_b");
    recs[2].v[2] = -0.5f;
    strcpy_s(recs[3].model, "wn_scythe_a");  // float residue only: not written
    recs[3].v[2] = -1.19209e-07f;
    const std::string body = Serialize(recs, 4);
    CHECK(body.find("wn_zero_a") == std::string::npos);
    CHECK(body.find("wn_scythe_a") == std::string::npos);
    CHECK(body.find("-0.0") == std::string::npos);
    CHECK(body.size() > 0 && body[0] == '#');
    int ok = 0;
    size_t pos = 0;
    while (pos < body.size()) {
        size_t e = body.find('\n', pos);
        if (e == std::string::npos) { e = body.size(); }
        const std::string line = body.substr(pos, e - pos);
        pos = e + 1;
        Rec r{};
        char why[128] = {};
        const LineResult lr = ParseLine(line.c_str(), r, why, sizeof(why));
        CHECK(lr == LineResult::Ok || lr == LineResult::Blank);
        if (lr != LineResult::Ok) { continue; }
        ++ok;
        const Rec& want = std::strcmp(r.model, "wn_axe_a") == 0 ? recs[0] : recs[2];
        for (int i = 0; i < kValues; ++i) { CHECK(Near(r.v[i], want.v[i])); }
    }
    CHECK(ok == 2);
}

static void TestLiveSide()
{
    CHECK(LiveSide(true, true) == 0);
    CHECK(LiveSide(false, true) == 1);
    CHECK(LiveSide(true, false) == 0);
    CHECK(LiveSide(false, false) == -1);
}

static void TestResolveStep()
{
    Resolve s{};
    // a new model, mesh read -> changed, model set
    CHECK(ResolveStep(s, 0x1000, "wn_axe_a_dm_a_hq.msh"));
    CHECK(std::strcmp(s.model, "wn_axe_a") == 0);
    // same model, same mesh -> no change
    CHECK(!ResolveStep(s, 0x1000, "wn_axe_a_dm_a_hq.msh"));
    // same model, a stage swap in place -> same key -> no change
    CHECK(!ResolveStep(s, 0x1000, "wn_axe_a_dm_b_hq.msh"));
    // same model, one unreadable read -> keeps the model (a transient fault never drops the record)
    CHECK(!ResolveStep(s, 0x1000, nullptr));
    CHECK(std::strcmp(s.model, "wn_axe_a") == 0);
    // a NEW model whose mesh is unreadable -> changed to NONE, never the previous model's record
    CHECK(ResolveStep(s, 0x2000, nullptr));
    CHECK(s.model[0] == 0);
    CHECK(!ResolveStep(s, 0x2000, nullptr));
    // ... read later -> changed, model set
    CHECK(ResolveStep(s, 0x2000, "wn_pistol_a_hq.msh"));
    CHECK(std::strcmp(s.model, "wn_pistol_a") == 0);
    // the SAME address now carries another mesh (a reused model address on a swap) -> changed
    CHECK(ResolveStep(s, 0x2000, "wn_meat_hook_a.msh"));
    CHECK(std::strcmp(s.model, "wn_meat_hook_a") == 0);
    // hand empty -> changed to none
    CHECK(ResolveStep(s, 0, nullptr));
    CHECK(s.model[0] == 0);
    CHECK(!ResolveStep(s, 0, nullptr));
}

// Jay 2026-12-09 (c) "On the weapon only" (trace docs/traces/20261209_1235_weapon_minors_c_d.md): the LEFT values act only when the
// live model is in the left hand, or the right's live model is gripped two-handed.
static void TestLeftValuesApply()
{
    CHECK(LeftValuesApply(1, false));    // the bow (live model in the left hand)
    CHECK(LeftValuesApply(1, true));
    CHECK(LeftValuesApply(0, true));     // right's weapon gripped two-handed
    CHECK(!LeftValuesApply(0, false));   // right holds the weapon, left hand free -> 0 (the deferred minor)
    CHECK(!LeftValuesApply(-1, false));  // nothing held
    CHECK(!LeftValuesApply(-1, true));
}

// Jay 2026-12-09 (c) "1 s after last step": an arrow-step burst saves once, kStepSaveDelayS after the LAST step.
static void TestSaveTimer()
{
    SaveTimer t{};
    CHECK(!SaveDue(t, 0.0));
    CHECK(!SaveDue(t, 100.0));           // nothing pending: never due
    SaveSoon(t, 10.0);                   // a step at 10.0
    CHECK(!SaveDue(t, 10.5));
    SaveSoon(t, 10.6);                   // another step re-arms from the LAST step
    CHECK(!SaveDue(t, 11.3));            // 1.0 s after the first step, 0.7 after the last: not yet
    CHECK(SaveDue(t, 11.6));             // 1.0 s after the last
    SaveDone(t);
    CHECK(!SaveDue(t, 50.0));            // saved: not due again
    SaveSoon(t, 20.0);
    SaveDone(t);                         // a Now save (release / Reset) disarms a pending step save
    CHECK(!SaveDue(t, 25.0));
    static_assert(kStepSaveDelayS == 1.0, "Jay's answer: 1 s after the last step");
}

int main()
{
    TestModelKey();
    TestParseLine();
    TestZeroAndSnap();
    TestSerialize();
    TestLiveSide();
    TestResolveStep();
    TestLeftValuesApply();
    TestSaveTimer();
    std::printf("weaponoffset_logic_test: %d failure(s)\n", g_fail);
    return g_fail;
}
