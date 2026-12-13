// vismarks.cpp - see vismarks.h. Plan docs/superpowers/plans/2026-12-10-enemy-visibility-markers-at-depth.md Task 4; trace
// docs/traces/20261210_1820_enemy_visibility_markers_at_depth.md. Facts (OUR gamedll 97046bba / engine e9fbfc2c, set-aside == deployed):
// ENGINE_ARCHITECTURE HUD / UI -> "THE ENEMY VISIBILITY MARKER" (HudPursuitIndicator +58F210, the per-marker update +590A80 and its
// fields, the skull colours, the viral switch +590770, the edge circle and its arrow, the prologue) and "A MATERIAL's DEPTH TEST" (our
// dim material's behind-only pass state); objmarks.cpp (the quad recipe with IGNORE_OCCLUDERS, the pack load, the 2 s settle, the
// seqlocked record, the shown table - verified in RUN OM6) - copied here, not shared, so the objective markers stay untouched.
//
// WHAT IT DOES:
//   - VisMarksUpdateHook (HUD job thread): a detour on gamedll +590A80 (HudPursuitMarker::Update(IBaseCamera*) - one marker placed;
//     callers +58FF70 and +58FCC0, two lists of up to 5). Runs the ORIGINAL unchanged, then reads what the game just decided for that
//     marker: visible, the world point +44, the state +40, the progress +88, the flags +100, ring +72 visible, the skull +56 colour
//     (GetColor), arrow +80 visible (= clamped to the edge circle); UPSERTED by marker into a 10-entry record (seqlock + writer lock).
//     Then, for a marker our quads show (g_shown, set by the tick): IUIElement::SetScale(marker, 0) - +590A80 re-sets the scale on every
//     visible call before it measures or places anything, so the hide lapses by itself and never changes the game's edge decision.
//   - VisMarksTick (game thread): exports + pack + the detour once; then per tick the published record -> up to 5 quad pairs (bright =
//     in front only, dim = behind only), each with the baked image for the game's ring frame / skull colour / state / viral version,
//     placed at the point facing the head at a constant apparent size. A marker with its arrow on keeps the game's flat edge marker.
//     Every hide path clears g_shown[k] FIRST - a marker is never left with neither for more than one update.
// THREADS: the hook runs on the game's UI job threads (INV-725; its FIRST line logs the thread). The tick runs on the game thread only
//   and owns every quad. g_shown is the only thing the hook reads from the tick; the record is the only thing the tick reads from it.
#include "vismarks.h"
#include "vismarks_logic.h"
#include "throwmarks_logic.h"   // QuadSizeM / FacingMatrix - the throw marks' verified size and facing

#include "boneblend.h"     // InstallSingleGameDetour - the shared verify / suspend / commit path
#include "camhook.h"       // CamHookGetRenderedViewMatrix - the head position (translation of the rendered view)
#include "cheats_game.h"   // cheatgame::LocalPlayer

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../common/log.h"

#define LOG(...) ::dlvr::LogTo("dlvr_ovr2xr.log", __VA_ARGS__)

// The Epic (EGL) build: +590A80 is on tools/egl_allowlist.tsv (-> 0x5909F0, trace 20261210_1820); the ModelObject CRTTI and the IGame*
// global are earlier rows.
#if __has_include("../common/buildrva.h")
#include "../common/buildrva.h"
#define DLVR_VM_GD_RVA(rva) ::dlvr::buildrva::Gd(rva)
#define DLVR_VM_EN_RVA(rva) ::dlvr::buildrva::Eng(rva)
#else
#define DLVR_VM_GD_RVA(rva) (rva)
#define DLVR_VM_EN_RVA(rva) (rva)
#endif

namespace dlvr {

// [DEP: ui_vismark_size] required-for=the markers' apparent size (VisMarkSizeDeg), degrees the 44-px marker canvas spans at any
//      distance. tree=PROBE-ONLY (tuning). Tier D: 2.2 = the canvas at Jay's objective-marker tuning (1.415 deg per 28 px). LIVE: read
//      every tick.
float VisMarkSizeDeg = 2.2f;

namespace {

struct NStr { const char* p; uint32_t len; uint32_t cap; };   // ttl::string_base<char> (as promptquad.cpp)

// ---- offsets (OUR gamedll; ENGINE_ARCHITECTURE "THE ENEMY VISIBILITY MARKER") ----
constexpr uintptr_t kUpdRva = 0x590A80;        // HudPursuitMarker::Update(IBaseCamera*) (EGL 0x5909F0 by egl_rva_table.py)
const unsigned char kUpdHead[17] = { 0x40, 0x55, 0x53, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xB9, 0x48, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00 };
constexpr size_t    kStateOff = 40;            // int: 0 Hide, 1 Show / Lost, 2 Spotted (+591090)
constexpr size_t    kPointOff = 44;            // float[3]: the world point the game projects
constexpr size_t    kSkullOff = 56;            // I_Icon (vis_indi_skull) view - the coloured one
constexpr size_t    kRingOff = 72;             // G_Progress (the filling ring)
constexpr size_t    kArrowOff = 80;            // I_Arrow - visible = the marker is clamped to the edge circle
constexpr size_t    kProgressOff = 88;         // float 0..1
constexpr size_t    kFlagsOff = 100;           // u8: 0x2 / 0x8 hide the ring, 0x40 viral version (+590770)
constexpr unsigned  kFlagViral = 0x40;
constexpr int       kRecs = 10;                // two lists of up to 5 (+58FF70 / +58FCC0)
constexpr int       kPairs = 5;                // the game's own per-list cap
constexpr ULONGLONG kStaleMs = 250;            // an entry not re-published for 250 ms is gone (ShowDecision's 0.25 s)
constexpr bool      kViralSupported = true;    // the viral read is settled (Task 0 R2): one image, dlvr_vis_viral
// ---- the prompt's spawn recipe (promptquad.cpp / throwmarks.cpp / objmarks.cpp, verified) ----
constexpr size_t    kGsoOff = 40;              // object / PlayerDI + 40 = IGSObject
constexpr size_t    kCtlOff = 24;              // model + 24 = IControlObject
constexpr size_t    kLevelGsoOff = 16;
constexpr size_t    kRttiNameOff = 152;
constexpr uintptr_t kModelObjRttiRva = 0x1CC50C0;
constexpr uintptr_t kGameRva = 0xA3F3B8;
constexpr int       kFlagClear = 40;
// 0x04 NO_ANIMATION (the game's recipe) | 0x80 IGNORE_OCCLUDERS (objmarks.cpp, D-444: without it the dim quad blinks out on head turns)
constexpr int       kFlagSet = 0x84;
constexpr int       kFlagIgnoreOccluders = 0x80;
const char* const   kMesh = "cleansing_door_b.msh";
const char* const   kPackName = "dlvr_vismarks_PC.rpack";
constexpr ULONGLONG kPackSettleMs = 2000;

using UpdFn = char(__fastcall*)(void* marker, void* baseCam);
using SetScaleFn = void(__fastcall*)(void* elem, float s);
using IsVisibleFn = bool(__fastcall*)(const void* elem);
using GetColorFn = float*(__fastcall*)(const void* view, float* out);   // vec3 by value = hidden return pointer
using GetLevelFn = void*(__fastcall*)(const void* gso);
using CreateObjectFn = void*(__fastcall*)(void* parentGso, const void* crtti, bool b, const NStr* name);
using SetMeshNameFn = void(__fastcall*)(void* model, const NStr* name);
using FlagFn = void(__fastcall*)(void* co, int flag);
using InitObjectFn = void(__fastcall*)(void* gso, void* parentGso);
using SetXformFn = void(__fastcall*)(void* co, const float* m);
using GsoFn = void(__fastcall*)(void* gso);
using ReplaceMaterialFn = bool(__fastcall*)(void* model, const NStr* oldName, const NStr* newName);
using EnableRenderingFn = void(__fastcall*)(void* model, bool on);
using GetIdFn = int(__fastcall*)(const void* gso);
using FindByIdFn = void*(__fastcall*)(const void* gso, int id);
using LoadPackFn = bool(__fastcall*)(void* game, const NStr* path, bool a3, bool a4, void** handle);
using FullPathFn = NStr*(__fastcall*)(NStr* out, const char* name);
using GetFlagsFn = int(__fastcall*)(const void* ctl);

UpdFn             g_trueUpd = nullptr;
SetScaleFn        g_setScale = nullptr;
IsVisibleFn       g_isVisible = nullptr;
GetColorFn        g_getColor = nullptr;
GetLevelFn        g_getLevel = nullptr;
CreateObjectFn    g_create = nullptr;
SetMeshNameFn     g_setMesh = nullptr;
FlagFn            g_clearFlag = nullptr;
FlagFn            g_setFlag = nullptr;
InitObjectFn      g_init = nullptr;
SetXformFn        g_setXform = nullptr;
GsoFn             g_activate = nullptr;
ReplaceMaterialFn g_replace = nullptr;
EnableRenderingFn g_enable = nullptr;
GetIdFn           g_getId = nullptr;
FindByIdFn        g_findById = nullptr;
LoadPackFn        g_loadPack = nullptr;
FullPathFn        g_fullPath = nullptr;
GetFlagsFn        g_getFlags = nullptr;        // OPTIONAL: the QUAD CREATED line's flags read-back
volatile LONG     g_hookReady = 0;         // 1 = the detour committed and every export resolved: the hook may act

// ---- published by the hook (UI job threads) -> the tick (game thread) ----
struct MarkRec {
    void* marker; int visible; float pt[3]; int state; float progress; unsigned flags; int ringShown; float col[3]; int colOk;
    int arrowShown; ULONGLONG ms;
};
volatile LONG     g_wLock = 0;             // writer lock: a busy writer drops its publish (counted)
volatile LONG     g_wSeq = 0;              // odd = writing
MarkRec           g_wRec[kRecs] = {};
// written by the tick, read by the hook: the marker pair k's quads are showing (null = none)
void* volatile    g_shown[kPairs] = {};
volatile LONG     g_nUpd = 0, g_nUpdWin = 0, g_nFlatHides = 0, g_nDropBusy = 0, g_nDropFull = 0, g_nReadFault = 0;

// ---- game-thread state ----
volatile LONG     g_tickReady = 0;         // 0 not tried, 1 ready, -1 refused
const void*       g_crtti = nullptr;
void*             g_game = nullptr;
bool              g_packOk = false;
ULONGLONG         g_packMs = 0;
void*             g_level = nullptr;
struct Quad {
    void* obj = nullptr;                   // our IGSObject (CreateObject's return); model = obj - 40
    int id = 0;
    bool failed = false;                   // create / swap refused on this level - not retried until the level changes
    int img = -1;                          // the image key whose material it has (-1 = the stock one)
};
struct Pair {
    Quad q[2];                             // [0] bright (in front only), [1] dim (behind only)
    bool shown = false;
    void* marker = nullptr;
};
Pair              g_pair[kPairs];
LONG              g_nCreate = 0, g_nSwapFail = 0, g_nSwaps = 0;
float             g_noImageCol[16][3] = {};   // the distinct skull colours with no image of ours (logged once each)
int               g_noImageN = 0;

// ---- SEH-guarded game access (no C++ objects in these frames) ----
bool ReadPtr(uintptr_t a, uintptr_t* out)
{
    __try { *out = *reinterpret_cast<const uintptr_t*>(a); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeHeadsMatch(uintptr_t a, const unsigned char* want, size_t n, bool* match)
{
    __try { *match = std::memcmp(reinterpret_cast<const void*>(a), want, n) == 0; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// what +590A80 just left on the marker
bool SafeReadMarker(void* marker, MarkRec* r)
{
    __try {
        const char* m = static_cast<const char*>(marker);
        r->visible = g_isVisible(marker) ? 1 : 0;
        const float* pt = reinterpret_cast<const float*>(m + kPointOff);
        r->pt[0] = pt[0]; r->pt[1] = pt[1]; r->pt[2] = pt[2];
        r->state = *reinterpret_cast<const int*>(m + kStateOff);
        r->progress = *reinterpret_cast<const float*>(m + kProgressOff);
        r->flags = *reinterpret_cast<const unsigned char*>(m + kFlagsOff);
        void* ring = *reinterpret_cast<void* const*>(m + kRingOff);
        r->ringShown = (ring && g_isVisible(ring)) ? 1 : 0;
        void* arrow = *reinterpret_cast<void* const*>(m + kArrowOff);
        r->arrowShown = (arrow && g_isVisible(arrow)) ? 1 : 0;
        void* skull = *reinterpret_cast<void* const*>(m + kSkullOff);
        r->colOk = 0;
        if (skull) {
            float c[4] = {};
            g_getColor(skull, c);
            r->col[0] = c[0]; r->col[1] = c[1]; r->col[2] = c[2];
            r->colOk = 1;
        }
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeSetScale(void* elem, float s)
{
    __try { g_setScale(elem, s); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeGetLevel(uintptr_t player, void** level)
{
    __try { *level = g_getLevel(reinterpret_cast<const void*>(player + kGsoOff)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeNameIs(const void* crtti, const char* want)
{
    __try {
        const char* nm = *reinterpret_cast<const char* const*>(static_cast<const char*>(crtti) + kRttiNameOff);
        return nm && std::strcmp(nm, want) == 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeLoadPack(void* game, const NStr* path, bool* ok)
{
    __try { *ok = g_loadPack(game, path, false, false, nullptr); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeFullPath(const char* name, NStr* out)
{
    __try { g_fullPath(out, name); return out->p != nullptr && out->len > 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeCreate(void* level, void** objOut, int* idOut, bool* idOk, int* flagsOut, bool* flagsOk)
{
    *flagsOk = false;
    __try {
        void* parent = static_cast<char*>(level) + kLevelGsoOff;
        void* obj = g_create(parent, g_crtti, false, nullptr);
        *objOut = obj;
        if (!obj) { return true; }
        char* model = static_cast<char*>(obj) - kGsoOff;
        NStr mesh{ kMesh, static_cast<uint32_t>(std::strlen(kMesh)), static_cast<uint32_t>(std::strlen(kMesh)) };
        g_setMesh(model, &mesh);
        g_clearFlag(model + kCtlOff, kFlagClear);
        g_setFlag(model + kCtlOff, kFlagSet);
        g_init(model + kGsoOff, parent);
        const float park[12] = { 1, 0, 0, 0, 0, 1, 0, -10000.0f, 0, 0, 1, 0 };   // far below the world until the first placement
        g_setXform(model + kCtlOff, park);
        g_activate(model + kGsoOff);
        g_enable(model, false);
        *idOut = g_getId(obj);
        *idOk = g_findById(parent, *idOut) == obj;
        if (g_getFlags) { *flagsOut = g_getFlags(model + kCtlOff); *flagsOk = true; }
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeAlive(void* level, void* obj, int id, bool* alive)
{
    __try { *alive = g_findById(static_cast<char*>(level) + kLevelGsoOff, id) == obj; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeReplace(void* obj, const char* mat, bool* ok)
{
    __try {
        NStr all{ "*", 1, 1 };
        NStr nw{ mat, static_cast<uint32_t>(std::strlen(mat)), static_cast<uint32_t>(std::strlen(mat)) };
        *ok = g_replace(static_cast<char*>(obj) - kGsoOff, &all, &nw);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeEnable(void* obj, bool on)
{
    __try { g_enable(static_cast<char*>(obj) - kGsoOff, on); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafePlace(void* obj, const float m[12])
{
    __try { g_setXform(static_cast<char*>(obj) - kGsoOff + kCtlOff, m); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

template <typename T> bool Exp(HMODULE m, const char* name, T* out)
{
    *out = reinterpret_cast<T>(GetProcAddress(m, name));
    return *out != nullptr;
}

// one int per baked image: ring 0..179, skull 180..182, viral 183
int ImageKey(const vismarks::Image& im)
{
    if (im.kind == 0) { return (im.frame - 1) * 3 + im.colour; }
    if (im.kind == 1) { return 180 + im.colour; }
    return 183;
}

// ---- the hook ----
void Publish(const MarkRec& r)
{
    if (InterlockedCompareExchange(&g_wLock, 1, 0) != 0) { InterlockedIncrement(&g_nDropBusy); return; }
    int at = -1, empty = -1, stale = -1;
    for (int i = 0; i < kRecs; ++i) {
        if (g_wRec[i].marker == r.marker) { at = i; break; }
        if (!g_wRec[i].marker) { if (empty < 0) { empty = i; } }
        else if (g_wRec[i].ms + kStaleMs < r.ms && stale < 0) { stale = i; }   // not r.ms - ms: another thread's newer stamp would wrap
    }
    if (at < 0) { at = empty >= 0 ? empty : stale; }
    if (at < 0) {
        InterlockedIncrement(&g_nDropFull);
    } else {
        InterlockedIncrement(&g_wSeq);   // odd: writing
        g_wRec[at] = r;
        InterlockedIncrement(&g_wSeq);   // even: settled
    }
    InterlockedExchange(&g_wLock, 0);
}

char __fastcall VisMarksUpdateHook(void* marker, void* baseCam)
{
    const char ret = g_trueUpd(marker, baseCam);
    if (g_hookReady != 1 || !marker) { return ret; }
    MarkRec r = {};
    r.marker = marker;
    r.ms = GetTickCount64();
    if (!SafeReadMarker(marker, &r)) { InterlockedIncrement(&g_nReadFault); return ret; }
    Publish(r);
    // the flat marker leaves the HUD only while our quads show this same marker - and never in an update where the game just clamped it
    // to the edge (its arrow on) or hid it: the tick drops the pair at its next run, the game's edge marker shows from this update on
    for (int k = 0; k < kPairs && r.visible && !r.arrowShown; ++k) {
        if (g_shown[k] == marker) {
            if (SafeSetScale(marker, 0.0f)) { InterlockedIncrement(&g_nFlatHides); }
            break;
        }
    }
    InterlockedIncrement(&g_nUpdWin);
    if (InterlockedIncrement(&g_nUpd) == 1) {
        // [PROBE: VISMARK] gate=none  site=FLAT  log-only=yes
        LOG("vismarks: [VISMARK] FIRST MARKER UPDATE (logged unconditionally) - marker %p, visible %d, point %.2f %.2f %.2f, state %d, "
            "progress %.3f, flags 0x%02X, ring shown %d, arrow shown %d, skull colour %s %.3f %.3f %.3f | thread %lu", marker, r.visible,
            r.pt[0], r.pt[1], r.pt[2], r.state, r.progress, r.flags, r.ringShown, r.arrowShown, r.colOk ? "read" : "*** not read ***",
            r.col[0], r.col[1], r.col[2], GetCurrentThreadId());
    }
    return ret;
}

// ---- the tick (game thread) ----
bool TickReady()
{
    if (g_tickReady != 0) { return g_tickReady == 1; }
    const HMODULE en = GetModuleHandleA("engine_x64_rwdi.dll");
    const HMODULE gd = GetModuleHandleA("gamedll_x64_rwdi.dll");
    const HMODULE fsd = GetModuleHandleA("filesystem_x64_rwdi.dll");
    if (!en || !gd || !fsd) { return false; }
    const char* miss = nullptr;
    if (!Exp(fsd, "?full_path@fs@@YA?BV?$string_base@D@ttl@@PEBD@Z", &g_fullPath)) { miss = "fs::full_path (filesystem)"; }
    else if (!Exp(en, "?SetScale@IUIElement@@QEAAXM@Z", &g_setScale)) { miss = "IUIElement::SetScale"; }
    else if (!Exp(en, "?IsVisible@IUIElement@@QEBA_NXZ", &g_isVisible)) { miss = "IUIElement::IsVisible"; }
    else if (!Exp(en, "?GetColor@IUIElementView@@QEBA?AVvec3@@XZ", &g_getColor)) { miss = "IUIElementView::GetColor"; }
    else if (!Exp(en, "?GetLevel@IGSObject@@QEBAPEAVILevel@@XZ", &g_getLevel)) { miss = "IGSObject::GetLevel"; }
    else if (!Exp(en, "?CreateObject@IGSObject@@QEAAPEAV1@AEBVCRTTI@@_NPEBV?$string_base@D@ttl@@@Z", &g_create)) { miss = "IGSObject::CreateObject"; }
    else if (!Exp(en, "?SetMeshName@IModelObject@@QEAAXAEBV?$string_base@D@ttl@@@Z", &g_setMesh)) { miss = "IModelObject::SetMeshName"; }
    else if (!Exp(en, "?ClearFlag@IControlObject@@QEAAXW4TYPE@COFlags@@@Z", &g_clearFlag)) { miss = "IControlObject::ClearFlag"; }
    else if (!Exp(en, "?SetFlag@IControlObject@@QEAAXW4TYPE@COFlags@@@Z", &g_setFlag)) { miss = "IControlObject::SetFlag"; }
    else if (!Exp(en, "?InitObject@IGSObject@@QEAAXPEAV1@@Z", &g_init)) { miss = "IGSObject::InitObject"; }
    else if (!Exp(en, "?SetWorldXform@IControlObject@@QEAAXAEBVmtx34@@@Z", &g_setXform)) { miss = "IControlObject::SetWorldXform"; }
    else if (!Exp(en, "?ActivateOnModule@IGSObject@@QEAAXXZ", &g_activate)) { miss = "IGSObject::ActivateOnModule"; }
    else if (!Exp(en, "?ReplaceMaterial@IModelObject@@QEAA_NAEBV?$string_base@D@ttl@@0@Z", &g_replace)) { miss = "IModelObject::ReplaceMaterial"; }
    else if (!Exp(en, "?EnableRendering@IModelObject@@QEAAX_N@Z", &g_enable)) { miss = "IModelObject::EnableRendering"; }
    else if (!Exp(en, "?GetID@IGSObject@@QEBAHXZ", &g_getId)) { miss = "IGSObject::GetID"; }
    else if (!Exp(en, "?FindObjectByID@IGSObject@@UEBAPEAV1@H@Z", &g_findById)) { miss = "IGSObject::FindObjectByID"; }
    else if (!Exp(en, "?LoadPack@IGame@@QEAA_NAEBV?$string_base@D@ttl@@_N1PEAPEAUSRPackHandle@1@@Z", &g_loadPack)) { miss = "IGame::LoadPack"; }
    if (!miss && !Exp(en, "?GetFlags@IControlObject@@QEBA?AW4TYPE@COFlags@@XZ", &g_getFlags)) {
        g_getFlags = nullptr;   // optional: the markers work without it; each QUAD CREATED line then says "flags not read"
    }
    if (miss) {
        InterlockedExchange(&g_tickReady, -1);
        // [PROBE: VISMARK] gate=none  site=FLAT  log-only=yes
        LOG("vismarks: [VISMARK] *** REFUSED *** (logged unconditionally) - missing export %s: the enemy visibility markers stay on the "
            "flat HUD this session", miss);
        return false;
    }
    uintptr_t game = 0;
    if (!ReadPtr(reinterpret_cast<uintptr_t>(en) + DLVR_VM_EN_RVA(kGameRva), &game) || !game) { return false; }   // not created yet: retried
    g_game = reinterpret_cast<void*>(game);
    g_crtti = reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(gd) + DLVR_VM_GD_RVA(kModelObjRttiRva));
    if (!SafeNameIs(g_crtti, "ModelObject")) {
        InterlockedExchange(&g_tickReady, -1);
        // [PROBE: VISMARK] gate=none  site=FLAT  log-only=yes
        LOG("vismarks: [VISMARK] *** REFUSED *** (logged unconditionally) - the class at gamedll +%llX is not named \"ModelObject\" (a "
            "different build): the enemy visibility markers stay on the flat HUD", static_cast<unsigned long long>(DLVR_VM_GD_RVA(kModelObjRttiRva)));
        return false;
    }
    const uintptr_t gdb = reinterpret_cast<uintptr_t>(gd);
    NStr path{ nullptr, 0, 0 };
    const bool havePath = SafeFullPath(kPackName, &path);
    char shownPath[260] = {};
    if (havePath) { std::snprintf(shownPath, sizeof(shownPath), "%.*s", static_cast<int>(path.len < 250 ? path.len : 250), path.p); }
    bool ok = false;
    const bool called = havePath && SafeLoadPack(g_game, &path, &ok);
    g_packOk = called && ok;
    g_packMs = GetTickCount64();
    // the prologue is compared before the detour goes in; no pack = no detour (every marker stays flat)
    bool match = false;
    const bool read = SafeHeadsMatch(gdb + DLVR_VM_GD_RVA(kUpdRva), kUpdHead, sizeof(kUpdHead), &match);
    int attempts = 0;
    bool hooked = false;
    if (g_packOk && read && match) {
        hooked = InstallSingleGameDetour(gdb + DLVR_VM_GD_RVA(kUpdRva), kUpdHead, sizeof(kUpdHead), reinterpret_cast<void*>(&VisMarksUpdateHook),
                                         reinterpret_cast<void**>(&g_trueUpd), "vismarks HudPursuitMarker::Update +590A80", &attempts);
    }
    if (hooked) { InterlockedExchange(&g_hookReady, 1); }
    InterlockedExchange(&g_tickReady, hooked ? 1 : -1);
    // [PROBE: VISMARK] gate=none  site=FLAT  log-only=yes
    LOG("vismarks: [VISMARK] %s (logged unconditionally) - 17 exports resolved; IGame %p; class \"ModelObject\" (name checked); "
        "fs::full_path(\"%s\") = \"%s\"; LoadPack %s; 184 images x2 expected in the pack | thread %lu",
        hooked ? "READY" : "*** REFUSED - the enemy visibility markers stay on the flat HUD this session ***", g_game, kPackName,
        havePath ? shownPath : "*** FAULTED / EMPTY ***", !called ? "*** NOT CALLED / FAULTED ***" : ok ? "true" : "*** FALSE ***",
        GetCurrentThreadId());
    // [PROBE: VISMARK] gate=none  site=FLAT  log-only=yes
    LOG("vismarks: [VISMARK] DETOUR vismarks HudPursuitMarker::Update at gamedll +%llX: prologue %s, %s (%d attempt(s))",
        static_cast<unsigned long long>(DLVR_VM_GD_RVA(kUpdRva)), !read ? "*** UNREADABLE ***" : match ? "matches" : "*** DIFFERS ***",
        hooked ? "COMMITTED" : (g_packOk && read && match ? "*** NOT INSTALLED ***" : "not installed (no pack or prologue)"), attempts);
    return hooked;
}

enum WhyIx { kWhyShow = 0, kWhyStale, kWhyNotVisible, kWhyNoPoint, kWhyClamped, kWhyNoImage, kWhyViral, kWhyDegenerate, kWhyNotReady,
             kWhyOverMax, kWhyFault, kWhySettle, kWhyUnused, kWhyCount };
LONG              g_notShown[kWhyCount] = {};   // game thread only
const char* const kWhyName[kWhyCount] = { "shown", "the game stopped updating it (> 250 ms)", "the game hides it", "no world point",
                                          "clamped to the edge (the game's flat edge marker)", "no image of ours for its colour",
                                          "viral, unsupported", "head straight above / below the marker",
                                          "no rendered view matrix (head) / no level", "more than 5 markers", "create / swap / place failed",
                                          "the pack loaded < 2 s ago (the material swap waits)",
                                          "no showable marker for this pair this tick (its marker went, was clamped or hidden)" };
int WhyOf(vismarks::Why w)
{
    switch (w) {
    case vismarks::Why::Show: return kWhyShow;
    case vismarks::Why::Stale: return kWhyStale;
    case vismarks::Why::NotVisible: return kWhyNotVisible;
    case vismarks::Why::NoPoint: return kWhyNoPoint;
    case vismarks::Why::Clamped: return kWhyClamped;
    case vismarks::Why::NoImage: return kWhyNoImage;
    case vismarks::Why::Viral: return kWhyViral;
    case vismarks::Why::Degenerate: return kWhyDegenerate;
    case vismarks::Why::NotReady: return kWhyNotReady;
    }
    return kWhyFault;
}

// touch = our quads' level is the player's level now: only then are they touched (each re-found by id first)
void HidePair(int k, int why, bool touch)
{
    Pair& p = g_pair[k];
    InterlockedExchangePointer(const_cast<void**>(&g_shown[k]), nullptr);   // FIRST: the flat marker is back at the next update
    if (p.shown && touch) {
        for (Quad& q : p.q) {
            bool alive = false;
            if (q.obj && SafeAlive(g_level, q.obj, q.id, &alive) && alive) { SafeEnable(q.obj, false); }
        }
        p.shown = false;   // its HIDE line cut for 1.2 (trace 20261213_2130)
    }
    if (!p.shown) { p.marker = nullptr; }
}
void ForgetLevel(void* level)
{
    for (int k = 0; k < kPairs; ++k) {
        InterlockedExchangePointer(const_cast<void**>(&g_shown[k]), nullptr);
        g_pair[k] = Pair{};   // the objects went with their level: never touched again
    }
    g_level = level;
}

// one quad of pair k on g_level: created / re-found, material = the image (bright or dim); false = not usable this tick
bool EnsureQuad(int k, int which, const vismarks::Image& im, ULONGLONG now, int* why)
{
    Quad& q = g_pair[k].q[which];
    *why = kWhyFault;
    if (q.failed) { return false; }
    if (q.obj) {
        bool alive = false;
        if (!SafeAlive(g_level, q.obj, q.id, &alive) || !alive) { q.obj = nullptr; q.img = -1; g_pair[k].shown = false; }
    }
    if (!q.obj) {
        void* obj = nullptr;
        int id = 0;
        bool idOk = false;
        int flags = 0;
        bool flagsOk = false;
        const bool called = SafeCreate(g_level, &obj, &id, &idOk, &flags, &flagsOk);
        const LONG n = ++g_nCreate;
        if (!called || !obj || !idOk) { q.failed = true; } else { q.obj = obj; q.id = id; }
        const char* occ = !flagsOk ? "not read (GetFlags export missing, or the create returned no object / faulted)"
                        : (flags & kFlagIgnoreOccluders) ? "IGNORE_OCCLUDERS set"
                        : "*** IGNORE_OCCLUDERS NOT set - the raster occlusion still tests this quad ***";
        // [PROBE: VISMARK] gate=none  site=HEADSET  log-only=yes
        LOG("vismarks: [VISMARK] %s (logged unconditionally, #%ld) - pair %d %s, level %p: CreateObject(ModelObject) %s -> object %p, id %d %s | "
            "flags 0x%X: %s",
            q.obj ? "QUAD CREATED" : "*** QUAD NOT CREATED - this pair's marker stays flat on this level ***", n, k, which ? "dim" : "bright",
            g_level, called ? "returned" : "FAULTED", obj, id, idOk ? "(FindObjectByID hands it back)" : "*** FindObjectByID does NOT hand it back ***",
            static_cast<unsigned>(flags), occ);
        if (!q.obj) { return false; }
    }
    const int key = ImageKey(im);
    if (q.img != key) {
        if (now - g_packMs < kPackSettleMs) { *why = kWhySettle; return false; }   // the pack's registration timing is not read (promptquad's 2 s)
        char base[48] = {};
        char mat[64] = {};
        if (vismarks::ImageName(im, which != 0, base, static_cast<int>(sizeof(base))) < 0) { *why = kWhyNoImage; return false; }
        std::snprintf(mat, sizeof(mat), "%s.mat", base);
        bool ok = false;
        const bool called = SafeReplace(q.obj, mat, &ok);
        if (!called || !ok) {
            q.failed = true;
            const LONG n = ++g_nSwapFail;
            // [PROBE: VISMARK] gate=none  site=HEADSET  log-only=yes
            LOG("vismarks: [VISMARK] *** SWAP FAILED (#%ld) - ReplaceMaterial(\"*\" -> \"%s\") on pair %d's object %p %s: this pair's marker "
                "stays flat on this level ***", n, mat, k, q.obj, !called ? "FAULTED" : "returned FALSE");
            return false;
        }
        q.img = key;
        ++g_nSwaps;
    }
    return true;
}

void NoteNoImage(const float col[3])
{
    for (int i = 0; i < g_noImageN; ++i) {
        if (std::fabs(g_noImageCol[i][0] - col[0]) < 0.01f && std::fabs(g_noImageCol[i][1] - col[1]) < 0.01f &&
            std::fabs(g_noImageCol[i][2] - col[2]) < 0.01f) { return; }
    }
    if (g_noImageN >= 16) { return; }
    g_noImageCol[g_noImageN][0] = col[0]; g_noImageCol[g_noImageN][1] = col[1]; g_noImageCol[g_noImageN][2] = col[2];
    ++g_noImageN;
    // [PROBE: VISMARK] gate=none  site=HEADSET  log-only=yes
    LOG("vismarks: [VISMARK] NO IMAGE (once per colour) - the game's skull colour %.3f %.3f %.3f matches none of white / red / yellow: "
        "that marker stays on the flat HUD", col[0], col[1], col[2]);
}

}  // namespace

void VisMarksTick()
{
    if (!TickReady()) { return; }
    const ULONGLONG now = GetTickCount64();
    void* level = nullptr;
    const uintptr_t pl = cheatgame::LocalPlayer();
    if (pl && !SafeGetLevel(pl, &level)) { level = nullptr; }
    // the published markers
    MarkRec rec[kRecs] = {};
    const LONG s1 = g_wSeq;
    if (s1 & 1) { return; }   // being written: next tick
    for (int i = 0; i < kRecs; ++i) { rec[i] = g_wRec[i]; }
    if (g_wSeq != s1) { return; }   // torn: next tick
    float vm[12] = {};
    unsigned age = 0;
    const bool haveHead = CamHookGetRenderedViewMatrix(vm, &age);
    const float head[3] = { vm[3], vm[7], vm[11] };
    float size = VisMarkSizeDeg;
    if (!(size >= 0.5f)) { size = 0.5f; }
    if (size > 5.0f) { size = 5.0f; }
    if (level && level != g_level) { ForgetLevel(level); }
    const bool quadsReady = haveHead && level != nullptr && level == g_level;
    // pass 1: decide every marker; the showable ones become candidates
    struct Cand { int rec; vismarks::Image im; float m[12]; float dist; float sizeM; };
    Cand cand[kRecs] = {};
    int nCand = 0;
    for (int i = 0; i < kRecs; ++i) {
        const MarkRec& r = rec[i];
        if (!r.marker) { continue; }
        const double ageS = now >= r.ms ? static_cast<double>(now - r.ms) / 1000.0 : -1.0;
        if (ageS > 1.0) { continue; }   // long gone (an old upsert slot): not counted
        const bool viral = (r.flags & kFlagViral) != 0;
        const int colour = r.colOk ? vismarks::ColourIndex(r.col) : -1;
        // the ring shows only in Show / Lost (state 1); Hide (0) and Spotted (2) take it to opacity 0 (hud.xui 16964-17034)
        const bool ringShown = r.ringShown != 0 && r.state == 1;
        vismarks::Image im{};
        const bool imageOk = vismarks::PickImage(r.state, ringShown, r.progress, colour, viral, kViralSupported, &im);
        const bool pointNonZero = std::isfinite(r.pt[0]) && std::isfinite(r.pt[1]) && std::isfinite(r.pt[2]) &&
                                  !(r.pt[0] == 0.0f && r.pt[1] == 0.0f && r.pt[2] == 0.0f);
        float m[12] = {};
        float dist = 0.0f, sizeM = 0.0f;
        bool facingOk = false;
        if (quadsReady && pointNonZero && imageOk) {
            const float dx = r.pt[0] - head[0], dy = r.pt[1] - head[1], dz = r.pt[2] - head[2];
            dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            sizeM = throwmarks::QuadSizeM(dist, size) * im.scale;
            facingOk = sizeM > 0.0f && throwmarks::FacingMatrix(r.pt, head, sizeM, m);
        }
        const vismarks::Why w = vismarks::ShowDecision(ageS, r.visible != 0, pointNonZero, r.arrowShown != 0, imageOk, viral,
                                                       kViralSupported, facingOk, quadsReady);
        if (w == vismarks::Why::NoImage && !viral && r.colOk) { NoteNoImage(r.col); }
        // (the EDGE line and its clamped-marker set cut for 1.2, trace 20261213_2130; a clamped marker is counted below as before)
        if (w != vismarks::Why::Show) { ++g_notShown[WhyOf(w)]; continue; }
        Cand& c = cand[nCand++];
        c.rec = i;
        c.im = im;
        std::memcpy(c.m, m, sizeof(m));
        c.dist = dist;
        c.sizeM = sizeM;
    }
    // pass 2: a marker keeps the pair it had (no image shuffling when others come and go); pass 3: the rest take free pairs in order
    int pairOf[kRecs];
    bool used[kPairs] = {};
    for (int j = 0; j < nCand; ++j) {
        pairOf[j] = -1;
        for (int k = 0; k < kPairs; ++k) {
            if (!used[k] && g_pair[k].marker == rec[cand[j].rec].marker) { pairOf[j] = k; used[k] = true; break; }
        }
    }
    for (int j = 0; j < nCand; ++j) {
        if (pairOf[j] >= 0) { continue; }
        for (int k = 0; k < kPairs; ++k) {
            if (!used[k]) { pairOf[j] = k; used[k] = true; break; }
        }
    }
    for (int j = 0; j < nCand; ++j) {
        const MarkRec& r = rec[cand[j].rec];
        const vismarks::Image& im = cand[j].im;
        const float* m = cand[j].m;
        if (pairOf[j] < 0) { ++g_notShown[kWhyOverMax]; continue; }   // its flat marker stays (g_shown never names it)
        const int k = pairOf[j];
        Pair& p = g_pair[k];
        if (p.marker != r.marker) {
            InterlockedExchangePointer(const_cast<void**>(&g_shown[k]), nullptr);   // a different marker: no hide until it shows
            p.marker = r.marker;
        }
        int whyNot = kWhyFault;
        if (!EnsureQuad(k, 0, im, now, &whyNot) || !EnsureQuad(k, 1, im, now, &whyNot)) {
            ++g_notShown[whyNot];
            HidePair(k, whyNot, true);   // here level == g_level (quadsReady)
            continue;
        }
        if (!SafePlace(p.q[0].obj, m) || !SafePlace(p.q[1].obj, m)) {
            p.q[0].failed = true;
            ++g_notShown[kWhyFault];
            HidePair(k, kWhyFault, true);
            continue;
        }
        if (!p.shown) {
            SafeEnable(p.q[0].obj, true);
            SafeEnable(p.q[1].obj, true);
            p.shown = true;   // its SHOW line cut for 1.2 (trace 20261213_2130)
        }
        ++g_notShown[kWhyShow];
        // placed AND shown: the hook may hide this marker's flat one
        InterlockedExchangePointer(const_cast<void**>(&g_shown[k]), r.marker);
    }
    const bool touch = level != nullptr && level == g_level;
    for (int k = 0; k < kPairs; ++k) { if (!used[k]) { HidePair(k, kWhyUnused, touch); } }
    // the 5 s summary line cut for 1.2 (trace 20261213_2130); its counters are still kept by their writers
}

}  // namespace dlvr
