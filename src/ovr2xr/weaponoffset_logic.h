#pragma once
// The per-weapon controller grip offset - the pure part (no Windows, no game memory), unit-tested by
// src/tests/weaponoffset_logic_test.cpp. Trace docs/traces/20261209_1048_weapon_grip_offset.md; spec
// docs/superpowers/specs/2026-12-09-per-weapon-grip-offset-design.md (Jay 2026-12-09: "Per model", approach "1").
//
// A record = one weapon MODEL's twelve values: v[0..5] = six offsets in cm, in the grip frame like rig_hand_offset_*: {R fwd, R up,
// R right, L fwd, L up, L right}, each -10..10; v[6..11] = six angles in degrees ADDED to the hand-angle dials (trace
// docs/traces/20261209_1125_weapon_grip_rotation.md): {R bend A (rig_grip_pitch_deg), R bend B (yaw), R twist (roll), L bend A,
// L bend B, L twist}, each -90..90. The file dlvr\weapon_offsets.txt holds one record per line: "<model> rf ru rr lf lu lr  rA rB rT
// lA lB lT"; a line with only the six positions (the first build's format) still reads, angles 0; '#' = comment.
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace weaponoffset {

constexpr int   kModelMax  = 96;     // bytes of a model key incl. the terminator (the mesh read is <= 96 bytes, RhMeshName)
constexpr float kLimitCm   = 10.0f;  // same range as rig_hand_offset_*
constexpr float kLimitDeg  = 90.0f;  // the hand-angle dials allow 180; a per-weapon fix past 90 is a mis-set dial (approved addendum)
constexpr int   kPositions = 6;      // v[0..5] cm
constexpr int   kValues    = 12;     // + v[6..11] degrees

struct Rec {
    char  model[kModelMax];
    float v[kValues];
};

inline float LimitOf(int i) { return i < kPositions ? kLimitCm : kLimitDeg; }

// Round to 0.1 (what the menu shows). |x| < 0.05 -> +0 exactly, so a value stepped back to zero never stays as ~1e-7 or prints "-0.0".
inline float Snap01(float x)
{
    if (!(std::fabs(x) >= 0.05f)) { return 0.0f; }
    return static_cast<float>(std::round(static_cast<double>(x) * 10.0) / 10.0);
}

// Stage meshes whose stripped name is NOT their item's own model - found by tools/weapon_model_key_check.py over the 55 shipped paks
// (2026-12-09: 529 staged items, these 4 items the only mismatches): the Hellraid long sword wears wn_long_sword_a clean and
// wn_long_sword_a_hellraid_dm_a/b worn. MUST equal ALIASES in that tool.
struct Alias { const char* from; const char* to; };
constexpr Alias kAliases[] = { { "wn_long_sword_a_hellraid", "wn_long_sword_a" } };

// The MODEL key of a mesh name: lower-case, a trailing ".msh" dropped, then a trailing "_hq" / "_ho" / "_dm_<letter>" stripped
// REPEATEDLY (runtime names carry the stage BEFORE _hq: wn_long_knife_b_dm_a_hq.msh; one script item carries it after), then kAliases.
// False (out = "") for null / empty / a name longer than n-1 / nothing left.
inline bool ModelKey(const char* mesh, char* out, size_t n)
{
    if (!out || n == 0) { return false; }
    out[0] = 0;
    if (!mesh || !mesh[0]) { return false; }
    size_t len = std::strlen(mesh);
    if (len + 1 > n) { return false; }
    for (size_t i = 0; i < len; ++i) { out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(mesh[i]))); }
    out[len] = 0;
    if (len >= 4 && std::strcmp(out + len - 4, ".msh") == 0) { len -= 4; out[len] = 0; }
    for (;;) {
        if (len >= 3 && (std::strcmp(out + len - 3, "_hq") == 0 || std::strcmp(out + len - 3, "_ho") == 0)) {
            len -= 3;
        } else if (len >= 5 && std::strncmp(out + len - 5, "_dm_", 4) == 0 && out[len - 1] >= 'a' && out[len - 1] <= 'z') {
            len -= 5;
        } else {
            break;
        }
        out[len] = 0;
    }
    if (len == 0) { out[0] = 0; return false; }
    for (const Alias& a : kAliases) {
        if (std::strcmp(out, a.from) == 0) {
            if (std::strlen(a.to) + 1 > n) { out[0] = 0; return false; }
            strcpy_s(out, n, a.to);
            break;
        }
    }
    return true;
}

enum class LineResult { Ok, Blank, Refused, Clamped };

// One file line -> out. Blank = empty / whitespace / '#' comment. Refused = not a model + 6 or 12 finite numbers (why names it).
// Clamped = parsed, a value outside its range (cm -10..10, deg -90..90) was clamped (why names it). 6 numbers = positions only, the
// angles 0. The model is keyed (ModelKey), so a hand-typed mesh name works.
inline LineResult ParseLine(const char* line, Rec& out, char* why, size_t whyN)
{
    auto say = [&](const char* s) { if (why && whyN) { std::snprintf(why, whyN, "%s", s); } };
    say("");
    if (!line) { return LineResult::Blank; }
    const char* p = line;
    while (*p && std::isspace(static_cast<unsigned char>(*p))) { ++p; }
    if (!*p || *p == '#') { return LineResult::Blank; }
    char tok[kValues + 2][kModelMax] = {};
    int ntok = 0;
    while (*p) {
        while (*p && std::isspace(static_cast<unsigned char>(*p))) { ++p; }
        if (!*p) { break; }
        if (ntok == kValues + 2) { ++ntok; break; }
        size_t k = 0;
        while (*p && !std::isspace(static_cast<unsigned char>(*p))) {
            if (k + 1 >= sizeof(tok[0])) { say("a word longer than 95 characters"); return LineResult::Refused; }
            tok[ntok][k++] = *p++;
        }
        tok[ntok][k] = 0;
        ++ntok;
    }
    if (ntok != kPositions + 1 && ntok != kValues + 1) {
        char m[96];
        if (ntok > kValues + 2) {
            std::snprintf(m, sizeof(m), "expected a model name and 6 or 12 values, found more than %d", kValues + 1);
        } else {
            std::snprintf(m, sizeof(m), "expected a model name and 6 or 12 values, found %d value(s)", ntok - 1);
        }
        say(m);
        return LineResult::Refused;
    }
    Rec r{};
    if (!ModelKey(tok[0], r.model, sizeof(r.model))) { say("the model name keys to nothing"); return LineResult::Refused; }
    bool clamped = false;
    for (int i = 0; i < ntok - 1; ++i) {
        char* end = nullptr;
        const double d = std::strtod(tok[i + 1], &end);
        if (end == tok[i + 1] || *end != 0 || !std::isfinite(d)) {
            char m[96];
            std::snprintf(m, sizeof(m), "value %d ('%s') is not a number", i + 1, tok[i + 1]);
            say(m);
            return LineResult::Refused;
        }
        float f = static_cast<float>(d);
        const float lim = LimitOf(i);
        if (f > lim) { f = lim; clamped = true; }
        if (f < -lim) { f = -lim; clamped = true; }
        r.v[i] = f;
    }
    out = r;
    if (clamped) { say("a value outside its range (-10..10 cm, -90..90 degrees) was clamped"); return LineResult::Clamped; }
    return LineResult::Ok;
}

// No real change: every value rounds to 0 at the menu's 0.1 step (a stepped-back slider leaves ~1e-7 - Jay's run 2026-12-09).
inline bool AllZero(const Rec& r)
{
    for (float f : r.v) { if (Snap01(f) != 0.0f) { return false; } }
    return true;
}

// The file body: a header comment, then one line per record that is not all zero, 12 values at the menu's 0.1 (Snap01).
inline std::string Serialize(const Rec* recs, int n)
{
    std::string s = "# Dying Light VR - your per-weapon hand positions and angles (VR Comfort > Hands & Arms > This weapon writes this file).\n"
                    "# One weapon model per line: <model> R-fwd R-up R-right L-fwd L-up L-right (cm, -10..10), then R-bendA R-bendB\n"
                    "# R-twist L-bendA L-bendB L-twist (degrees, -90..90). These ADD to the hand position and hand angle sliders while\n"
                    "# you hold that model. Delete a line (or the file) to go back to those alone.\n";
    for (int i = 0; i < n; ++i) {
        if (!recs[i].model[0] || AllZero(recs[i])) { continue; }
        std::string line = recs[i].model;
        for (int k = 0; k < kValues; ++k) {
            char num[24];
            std::snprintf(num, sizeof(num), k == kPositions ? "  %.1f" : " %.1f", static_cast<double>(Snap01(recs[i].v[k])));
            line += num;
        }
        s += line;
        s += "\n";
    }
    return s;
}

// Which hand's model is live: the right, else the left; -1 = neither holds a model (fists / empty count as none).
inline int LiveSide(bool rightHasModel, bool leftHasModel)
{
    if (rightHasModel) { return 0; }
    if (leftHasModel) { return 1; }
    return -1;
}

// Whether the live record's LEFT values act (Jay 2026-12-09 (c): "On the weapon only"; trace
// docs/traces/20261209_1235_weapon_minors_c_d.md): the live model is IN the left hand (liveSide 1 - the bow), or the right hand's live
// model is gripped two-handed by the left (TwoHandGripping). A free left hand takes 0 from the record.
inline bool LeftValuesApply(int liveSide, bool leftGripping)
{
    return liveSide == 1 || (liveSide == 0 && leftGripping);
}

// The arrow-step save (Jay 2026-12-09 (c): "1 s after last step"): a burst of steps saves ONCE, kStepSaveDelayS after the LAST step.
// A slider release / Reset saves at once and disarms it (SaveDone). Times in seconds, any monotonic clock.
constexpr double kStepSaveDelayS = 1.0;
struct SaveTimer {
    bool   pending = false;
    double due = 0.0;
};
inline void SaveSoon(SaveTimer& t, double now)
{
    t.pending = true;
    t.due = now + kStepSaveDelayS;
}
inline void SaveDone(SaveTimer& t) { t.pending = false; }
inline bool SaveDue(const SaveTimer& t, double now) { return t.pending && now >= t.due; }

// The live model, resolved per call from the live hand's model pointer and its mesh name (nullptr = unreadable this call).
struct Resolve {
    unsigned long long item = 0;   // the model pointer the key below was resolved for (0 = none)
    bool read = false;             // the key was read for `item`
    char model[kModelMax] = {};    // "" = no model / not read yet
};

// One update. Returns true when the live model CHANGED (another key, or became none). A new pointer with an unreadable mesh goes to
// NONE (never the previous model's record) and is retried on later calls; an unreadable read for the SAME pointer keeps its key.
inline bool ResolveStep(Resolve& s, unsigned long long item, const char* meshOrNull)
{
    char key[kModelMax] = {};
    const bool have = item != 0 && meshOrNull && ModelKey(meshOrNull, key, sizeof(key));
    if (item != s.item) {
        s.item = item;
        s.read = have;
        const bool changed = std::strcmp(s.model, have ? key : "") != 0;
        strcpy_s(s.model, have ? key : "");
        return changed;
    }
    if (!have) { return false; }   // same pointer: keep what was read (or keep "none" until a read succeeds)
    s.read = true;
    if (std::strcmp(s.model, key) == 0) { return false; }
    strcpy_s(s.model, key);
    return true;
}

}  // namespace weaponoffset
