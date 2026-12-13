// The per-weapon controller grip offset - the runtime part. See weaponoffset.h; trace docs/traces/20261209_1048_weapon_grip_offset.md
// (+ the six angles: docs/traces/20261209_1125_weapon_grip_rotation.md).
#include "weaponoffset.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "../common/log.h"
#include "boneblend.h"        // ItemMeshName - the rig's own guarded mesh-name read (itemrel::RhMeshName)
#include "settings.h"         // DlvrFilePath
#include "twohand.h"          // TwoHandGripping - the left hand on the weapon (trace 20261209_1235_weapon_minors_c_d)
#include "weaponoffset_logic.h"

#define LOG(...) ::dlvr::LogTo("dlvr_ovr2xr.log", __VA_ARGS__)

namespace dlvr {

namespace {

using weaponoffset::Rec;

constexpr int kMaxRecs = 256;

// The table + the live model: written by the game thread (load, live-model change) and the menu thread (Set / Reset) - both under
// g_lock EXCLUSIVE, which also makes the seqlock below single-writer.
SRWLOCK g_lock = SRWLOCK_INIT;
Rec     g_recs[kMaxRecs] = {};
int     g_nRecs = 0;
volatile bool g_loaded = false;                        // set once, game thread, under g_lock (read unlocked as a fast check)
char    g_liveModel[weaponoffset::kModelMax] = {};      // "" = no live model

// The live record's twelve values (six cm, six degrees), published by seqlock for the per-frame readers (WeaponOffsetLocalM,
// WeaponOffsetAngleDeg - trace docs/traces/20261209_1125_weapon_grip_rotation.md).
constexpr int kN = weaponoffset::kValues;
static_assert(kN == 12, "weaponoffset.h declares the menu's arrays as float[12]");
volatile LONG g_seq = 0;
float         g_live[kN] = {};
const float   kZero[kN] = {};

// Whether the live record's LEFT values act (Jay 2026-12-09 (c) "On the weapon only"; trace 20261209_1235_weapon_minors_c_d):
// written by WeaponOffsetOnHeld (game thread, every CheckHeldItems call), read lock-free by the side-1 getters (locate / solve / submit).
volatile LONG g_leftOn = 0;

// The arrow-step save (Jay 2026-12-09 (c) "1 s after last step"): the timer and the model to name in the log are under g_lock;
// g_savePending mirrors timer.pending for WeaponOffsetSaveIfDue's lock-free fast check.
weaponoffset::SaveTimer g_saveTimer;
char                    g_saveModel[weaponoffset::kModelMax] = {};
volatile LONG           g_savePending = 0;

double NowS()
{
    static const double inv = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * inv;
}

// Game thread only.
weaponoffset::Resolve g_res;
uintptr_t             g_saidUnread = 0;   // the last item the "mesh unreadable" line was logged for (once per item)
int                   g_leftSaid = -1;    // the last g_leftOn logged (-1 = none yet: the first sample logs)
int                   g_leftWhySaid = -2; // the last live side logged with it

int FindLocked(const char* model)
{
    for (int i = 0; i < g_nRecs; ++i) {
        if (strcmp(g_recs[i].model, model) == 0) { return i; }
    }
    return -1;
}

// Under g_lock exclusive.
void PublishLocked(const float v[kN])
{
    InterlockedIncrement(&g_seq);   // odd: write in progress
    MemoryBarrier();
    for (int i = 0; i < kN; ++i) { g_live[i] = v[i]; }
    MemoryBarrier();
    InterlockedIncrement(&g_seq);   // even: settled
}

// Under g_lock exclusive: the live model's values (zeros without a record) -> the seqlock.
void RepublishLiveLocked()
{
    const int i = g_liveModel[0] ? FindLocked(g_liveModel) : -1;
    PublishLocked(i >= 0 ? g_recs[i].v : kZero);
}

void LoadLocked()
{
    g_loaded = true;
    char path[MAX_PATH] = {};
    if (!DlvrFilePath("weapon_offsets.txt", path, sizeof(path))) {
        // [PROBE: WEAPONOFFSET] gate=none (always)  site=FLAT+HEADSET  log-only=yes
        LOG("weaponoffset: [WEAPONOFFSET] FIRST (logged unconditionally) - could not build the path to dlvr\\weapon_offsets.txt - 0 "
            "records, every weapon uses the hand position sliders only; the menu's per-weapon values will not be saved");
        return;
    }
    FILE* f = nullptr;
    if (fopen_s(&f, path, "rb") != 0 || !f) {
        LOG("weaponoffset: [WEAPONOFFSET] FIRST (logged unconditionally) - no file at %s - 0 records, every weapon uses the hand "
            "position sliders only (the file is written when a per-weapon slider is first released)", path);
        return;
    }
    char line[512];
    int lineNo = 0, refused = 0, clamped = 0, dup = 0, full = 0, said = 0;
    while (fgets(line, sizeof(line), f)) {
        ++lineNo;
        Rec r{};
        char why[128] = {};
        const weaponoffset::LineResult lr = weaponoffset::ParseLine(line, r, why, sizeof(why));
        if (lr == weaponoffset::LineResult::Blank) { continue; }
        if (lr == weaponoffset::LineResult::Refused) {
            ++refused;
            if (said++ < 20) { LOG("weaponoffset: [WEAPONOFFSET] weapon_offsets.txt line %d REFUSED - %s", lineNo, why); }
            continue;
        }
        if (lr == weaponoffset::LineResult::Clamped) {
            ++clamped;
            if (said++ < 20) { LOG("weaponoffset: [WEAPONOFFSET] weapon_offsets.txt line %d (%s) - %s", lineNo, r.model, why); }
        }
        int i = FindLocked(r.model);
        if (i >= 0) {
            ++dup;
            if (said++ < 20) {
                LOG("weaponoffset: [WEAPONOFFSET] weapon_offsets.txt line %d repeats model %s - the LATER line wins", lineNo, r.model);
            }
        } else if (g_nRecs < kMaxRecs) {
            i = g_nRecs++;
        } else {
            ++full;
            if (said++ < 20) {
                LOG("weaponoffset: [WEAPONOFFSET] weapon_offsets.txt line %d (%s) REFUSED - the table holds %d models", lineNo, r.model,
                    kMaxRecs);
            }
            continue;
        }
        g_recs[i] = r;
    }
    fclose(f);
    LOG("weaponoffset: [WEAPONOFFSET] FIRST (logged unconditionally) - %s: %d model record(s) from %d line(s); refused %d, clamped %d, "
        "repeated %d, over the table %d. A record ADDS to the hand position sliders while that model is held",
        path, g_nRecs, lineNo, refused, clamped, dup, full);
}

// Under g_lock (shared or exclusive): one model's record ("" = no model held).
void LogModel(const char* why, const char* model)
{
    if (!model[0]) {
        LOG("weaponoffset: [WEAPONOFFSET] %s - no weapon model held (empty / fists / mesh not read) - per-weapon offset 0", why);
        return;
    }
    const int i = FindLocked(model);
    if (i < 0) {
        LOG("weaponoffset: [WEAPONOFFSET] %s - model %s, no record - per-weapon offset 0", why, model);
        return;
    }
    const float* v = g_recs[i].v;
    LOG("weaponoffset: [WEAPONOFFSET] %s - model %s: RIGHT fwd %+.1f up %+.1f right %+.1f | LEFT fwd %+.1f up %+.1f right %+.1f cm "
        "(added to the hand position sliders) | RIGHT bendA %+.1f bendB %+.1f twist %+.1f | LEFT bendA %+.1f bendB %+.1f twist %+.1f "
        "deg (added to the hand angle sliders)", why, model, static_cast<double>(v[0]), static_cast<double>(v[1]),
        static_cast<double>(v[2]), static_cast<double>(v[3]), static_cast<double>(v[4]), static_cast<double>(v[5]),
        static_cast<double>(v[6]), static_cast<double>(v[7]), static_cast<double>(v[8]), static_cast<double>(v[9]),
        static_cast<double>(v[10]), static_cast<double>(v[11]));
}

void SaveFile(const std::string& body)
{
    char p[MAX_PATH] = {}, tmp[MAX_PATH] = {};
    if (!DlvrFilePath("weapon_offsets.txt", p, sizeof(p))) {
        LOG("weaponoffset: [WEAPONOFFSET] save FAILED - could not build the path to dlvr\\weapon_offsets.txt");
        return;
    }
    _snprintf_s(tmp, sizeof(tmp), _TRUNCATE, "%s.tmp", p);
    FILE* f = nullptr;
    bool ok = fopen_s(&f, tmp, "wb") == 0 && f;
    if (ok) {
        ok = fwrite(body.data(), 1, body.size(), f) == body.size();
        fclose(f);
    }
    ok = ok && MoveFileExA(tmp, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) { DeleteFileA(tmp); }
    LOG("weaponoffset: [WEAPONOFFSET] save %s - %s (%u bytes)", ok ? "ok" : "FAILED", p, static_cast<unsigned>(body.size()));
}

}  // namespace

void WeaponOffsetOnHeld(uintptr_t rightModel, uintptr_t leftModel, bool rightFists, bool leftFists)
{
    if (!g_loaded) {
        AcquireSRWLockExclusive(&g_lock);
        if (!g_loaded) { LoadLocked(); }
        ReleaseSRWLockExclusive(&g_lock);
    }
    const int side = weaponoffset::LiveSide(rightModel != 0 && !rightFists, leftModel != 0 && !leftFists);
    // (c) the LEFT values act only while the left hand is on the weapon (trace 20261209_1235_weapon_minors_c_d).
    // Only while the LEFT hand is the support: a gun wielded LEFT is gripped by the RIGHT hand, and its LEFT values were tuned for the
    // left hand on the handguard (F5b stage 2, trace 20261212_1030).
    const bool gripping = TwoHandGripping() && !TwoHandSupportRight();
    const int leftOn = weaponoffset::LeftValuesApply(side, gripping) ? 1 : 0;
    if (leftOn != static_cast<int>(InterlockedCompareExchange(&g_leftOn, 0, 0))) { InterlockedExchange(&g_leftOn, leftOn); }
    if (leftOn != g_leftSaid || (leftOn && side != g_leftWhySaid)) {
        // [PROBE: WEAPONOFFSET] gate=none (first sample unconditionally, then each change)  site=FLAT+HEADSET  log-only=yes
        LOG("weaponoffset: [WEAPONOFFSET] LEFT hand per-weapon values %s - %s%s (sampled at the held-item check)",
            leftOn ? "ON" : "OFF",
            leftOn ? (side == 1 ? "the weapon is in the left hand" : "the left hand grips the weapon two-handed")
                   : (side < 0 ? "no weapon model held" : "the left hand is free (a held weapon's LEFT values give 0)"),
            g_leftSaid < 0 ? " - FIRST (logged unconditionally)" : "");
        g_leftSaid = leftOn;
        g_leftWhySaid = side;
    }
    const uintptr_t item = side == 0 ? rightModel : (side == 1 ? leftModel : 0);
    char mesh[weaponoffset::kModelMax] = {};
    const bool read = item != 0 && ItemMeshName(item, mesh, sizeof(mesh));
    const bool keyedForItem = g_res.item == item && g_res.read;   // a transient fault after a good read keeps the key: no line
    if (item != 0 && !read && !keyedForItem && g_saidUnread != item) {
        g_saidUnread = item;
        LOG("weaponoffset: [WEAPONOFFSET] %s hand model %p: mesh name unreadable - no per-weapon offset for it until it reads",
            side == 1 ? "LEFT" : "RIGHT", reinterpret_cast<void*>(item));
    }
    if (!weaponoffset::ResolveStep(g_res, static_cast<unsigned long long>(item), read ? mesh : nullptr)) { return; }
    AcquireSRWLockExclusive(&g_lock);
    strcpy_s(g_liveModel, g_res.model);
    RepublishLiveLocked();   // (its "live model changed" line cut for 1.2, trace 20261213_2130; the save lines still name the model)
    ReleaseSRWLockExclusive(&g_lock);
}

bool WeaponOffsetLocalM(int side, float out[3])
{
    out[0] = out[1] = out[2] = 0.0f;
    if (side < 0 || side > 1) { return false; }
    if (side == 1 && InterlockedCompareExchange(&g_leftOn, 0, 0) == 0) { return false; }   // (c) a free left hand: 0
    float v[3] = { 0, 0, 0 };
    for (int tries = 0; tries < 16; ++tries) {
        const LONG s1 = g_seq;
        if (s1 & 1) { YieldProcessor(); continue; }
        MemoryBarrier();
        v[0] = g_live[side * 3 + 0];
        v[1] = g_live[side * 3 + 1];
        v[2] = g_live[side * 3 + 2];
        MemoryBarrier();
        if (g_seq == s1) { break; }
        if (tries == 15) { return false; }   // a writer kept the slot busy: no per-weapon part this frame (never a torn value)
    }
    // v = {fwd, up, right} cm -> the grip frame (x right, y up, z = -forward), metres - as RigHandOffsetLocalM
    out[0] = 0.01f * v[2];
    out[1] = 0.01f * v[1];
    out[2] = -0.01f * v[0];
    return out[0] != 0.0f || out[1] != 0.0f || out[2] != 0.0f;
}

float WeaponOffsetAngleDeg(int side, int which)
{
    if (side < 0 || side > 1 || which < 0 || which > 2) { return 0.0f; }
    if (side == 1 && InterlockedCompareExchange(&g_leftOn, 0, 0) == 0) { return 0.0f; }   // (c) a free left hand: 0
    const int idx = weaponoffset::kPositions + side * 3 + which;
    for (int tries = 0; tries < 16; ++tries) {
        const LONG s1 = g_seq;
        if (s1 & 1) { YieldProcessor(); continue; }
        MemoryBarrier();
        const float a = g_live[idx];
        MemoryBarrier();
        if (g_seq == s1) { return a; }
    }
    return 0.0f;   // a writer kept the slot busy: no per-weapon angle this solve (never a torn value)
}

bool WeaponOffsetLive(char* model, size_t n, float v[12])
{
    for (int i = 0; i < kN; ++i) { v[i] = 0.0f; }
    if (model && n) { model[0] = 0; }
    AcquireSRWLockShared(&g_lock);
    const bool have = g_loaded && g_liveModel[0] != 0;
    if (have) {
        if (model && n) { strcpy_s(model, n, g_liveModel); }
        const int i = FindLocked(g_liveModel);
        if (i >= 0) { for (int k = 0; k < kN; ++k) { v[k] = g_recs[i].v[k]; } }
    }
    ReleaseSRWLockShared(&g_lock);
    return have;
}

void WeaponOffsetSet(const char* model, const float v[12], WeaponOffsetSave mode)
{
    if (!model || !model[0]) { return; }
    const bool save = mode == WeaponOffsetSave::Now;
    std::string body;
    AcquireSRWLockExclusive(&g_lock);
    if (!g_loaded) {
        ReleaseSRWLockExclusive(&g_lock);
        LOG("weaponoffset: [WEAPONOFFSET] set for %s IGNORED - the file is not loaded yet (no held item seen)", model);
        return;
    }
    int i = FindLocked(model);
    if (i < 0) {
        if (g_nRecs >= kMaxRecs) {
            ReleaseSRWLockExclusive(&g_lock);
            LOG("weaponoffset: [WEAPONOFFSET] set for %s REFUSED - the table holds %d models", model, kMaxRecs);
            return;
        }
        i = g_nRecs++;
        Rec r{};
        strcpy_s(r.model, model);
        g_recs[i] = r;
    }
    for (int k = 0; k < kN; ++k) {
        const float lim = weaponoffset::LimitOf(k);
        float f = v[k];
        if (f > lim) { f = lim; }
        if (f < -lim) { f = -lim; }
        g_recs[i].v[k] = weaponoffset::Snap01(f);   // the 0.1 the menu shows (a stepped-back value is exactly 0 - Jay's run 12-09)
    }
    if (strcmp(model, g_liveModel) == 0) { RepublishLiveLocked(); }
    if (save) {
        body = weaponoffset::Serialize(g_recs, g_nRecs);   // the whole table: any pending arrow step is in it
        LogModel(strcmp(model, g_liveModel) == 0 ? "saved (the live model)" : "saved (NOT the live model - the row named it)", model);
        weaponoffset::SaveDone(g_saveTimer);
        InterlockedExchange(&g_savePending, 0);
    } else if (mode == WeaponOffsetSave::Soon) {
        // (c) an arrow step: saved once, kStepSaveDelayS after the LAST step (WeaponOffsetSaveIfDue, OverlayPoll)
        weaponoffset::SaveSoon(g_saveTimer, NowS());
        strcpy_s(g_saveModel, model);
        InterlockedExchange(&g_savePending, 1);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (save) { SaveFile(body); }
}

void WeaponOffsetReset(const char* model)
{
    WeaponOffsetSet(model, kZero, WeaponOffsetSave::Now);
}

void WeaponOffsetSaveIfDue()
{
    if (InterlockedCompareExchange(&g_savePending, 0, 0) == 0) { return; }
    const double now = NowS();
    std::string body;
    AcquireSRWLockExclusive(&g_lock);
    const bool due = weaponoffset::SaveDue(g_saveTimer, now);
    if (due) {
        body = weaponoffset::Serialize(g_recs, g_nRecs);
        LogModel(strcmp(g_saveModel, g_liveModel) == 0 ? "saved after arrow steps (the live model)"
                                                       : "saved after arrow steps (NOT the live model - the row named it)",
                 g_saveModel);
        weaponoffset::SaveDone(g_saveTimer);
        InterlockedExchange(&g_savePending, 0);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (due) { SaveFile(body); }
}

}  // namespace dlvr
