// throwmarks.cpp - see throwmarks.h. Plan docs/superpowers/plans/2026-12-10-multithrow-marks-at-depth.md Task 4; trace
// docs/traces/20261210_1400_throw_marks_at_depth.md. Facts (OUR gamedll 97046bba / engine e9fbfc2c, set-aside == deployed):
// ENGINE_ARCHITECTURE "THROWING STARS" -> "THE MARKS ON SCREEN" (the widget, the pool, the per-frame update, the HumanAI getter, the
// prologue, the EGL rows); INV-767 (our materials pack, the lamp material - additive, no tint); promptquad.cpp (the ModelObject recipe,
// the pack load, the 2 s settle, the placement frame - all verified in the in-world prompt's runs).
//
// WHAT IT DOES:
//   - ThrowMarksHudHook (HUD job thread): a detour on gamedll +5AFD10, HudThrowTargetIndicator's slot-178 update. The ORIGINAL runs
//     first, unchanged. Then, feature on: for each pool element (widget +88 / count +96, max 5) the marked object (+40) and the game's
//     blink flag (+56); the object's point by the SAME call the game makes (control object +24, vtable slot 57) - but only when that slot
//     IS +609410 (HumanAI's pure getter, three float reads); + 0.4 m on Y as the game does; the object's level (IGSObject::GetLevel).
//     Published under a seqlock. Then a slot whose object is the one our quad shows (g_shownObj[i], set by the tick) is hidden:
//     IUIElement::SetVisible(element, false) - the game re-sets it at its next update, so the hide holds only while we keep asking.
//   - ThrowMarksTick (game thread): exports + pack + detour once; then per tick, per slot: a quad (the prompt's ModelObject recipe,
//     cleansing_door_b.msh, one per slot, kept by id per level), white or red material (the game's blink), placed at the point facing
//     the head at a constant apparent size (throwmarks_logic.h). Every hide path clears g_shownObj[i] - a mark is never left with neither.
// THREADS: the hook runs on any of the game's UI job threads (INV-725) - one writer lock (a busy writer drops its publish) and a seqlock;
//   the tick runs on the game thread only and owns every quad. g_shownObj[] is the only thing the hook reads from the tick.
#include "throwmarks.h"
#include "throwmarks_logic.h"

#include "boneblend.h"   // InstallSingleGameDetour - the shared verify / suspend / commit path
#include "camhook.h"     // CamHookGetRenderedViewMatrix - the head position (translation of the rendered view)

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../common/log.h"

#define LOG(...) ::dlvr::LogTo("dlvr_ovr2xr.log", __VA_ARGS__)

// The Epic (EGL) build: every fixed rva is on tools/egl_allowlist.tsv (+5AFD10 / +609410 added for this, trace 20261210_1400; the
// ModelObject CRTTI and the IGame* global are the prompt's rows).
#if __has_include("../common/buildrva.h")
#include "../common/buildrva.h"
#define DLVR_TM_GD_RVA(rva) ::dlvr::buildrva::Gd(rva)
#define DLVR_TM_EN_RVA(rva) ::dlvr::buildrva::Eng(rva)
#else
#define DLVR_TM_GD_RVA(rva) (rva)
#define DLVR_TM_EN_RVA(rva) (rva)
#endif

namespace dlvr {

// The feature has NO switch (Jay 2026-12-10 after RUN TM1: "On. It shouldn't be a menu toggle either, just bake it"; trace
// 20261210_1440 - the key inworld_throw_marks is retired, kRetiredKeys). It needs the two data files (DW/Data/dlvr_marks_PC.rpack,
// DW/Data/optimized_DLC28_dx11.mp); without them READY prints REFUSED and every mark stays on the flat HUD.
// [DEP: ui_throwmark_size] required-for=the marks' apparent size (ThrowMarkSizeDeg), degrees the arrow spans at any distance. 1.8 = the
//      flat arrow's size on Jay's headset (26 UI px ~ 30.7 eye px, INV-529 / INV-539 - plan Global Constraints). Tier D (Jay tunes).
//      LIVE: read every tick.
float ThrowMarkSizeDeg = 1.8f;

namespace {

struct NStr { const char* p; uint32_t len; uint32_t cap; };   // ttl::string_base<char> (as promptquad.cpp)

// ---- offsets (OUR gamedll; ENGINE_ARCHITECTURE "THE MARKS ON SCREEN") ----
constexpr size_t    kPoolOff = 88;             // widget: IUIElement** pool
constexpr size_t    kPoolCountOff = 96;        // widget: u32 count
constexpr size_t    kElemObjOff = 40;          // element: the marked object (null = free)
constexpr size_t    kElemBlinkOff = 56;        // element: u8, RetainWarningBlink started
constexpr size_t    kCtlOff = 24;              // object -> IControlObject
constexpr size_t    kGsoOff = 40;              // object -> IGSObject
constexpr size_t    kSlot57Off = 0x1C8;        // control-object vtable slot 57 (the game's +456 call)
constexpr float     kLiftY = 0.4f;             // the game adds 0.4 on Y before projecting (+5AFD10)
constexpr int       kSlots = 5;                // the pool in OUR hud.xui (G_0 .. G_4)
constexpr uintptr_t kHudUpdRva = 0x5AFD10;     // HudThrowTargetIndicator slot 178 (EGL 0x5AFC80)
constexpr uintptr_t kGetterRva = 0x609410;     // HumanAI control-object slot 57 (EGL 0x609380)
const unsigned char kHudUpdHead[16] = { 0x4C, 0x8B, 0xDC, 0x55, 0x56, 0x49, 0x8D, 0x6B, 0xA1, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00 };
// ---- the prompt's spawn recipe (promptquad.cpp, verified) ----
constexpr size_t    kLevelGsoOff = 16;
constexpr size_t    kRttiNameOff = 152;
constexpr uintptr_t kModelObjRttiRva = 0x1CC50C0;
constexpr uintptr_t kGameRva = 0xA3F3B8;
constexpr int       kFlagClear = 40;
constexpr int       kFlagSet = 4;
const char* const   kMesh = "cleansing_door_b.msh";
const char* const   kPackName = "dlvr_marks_PC.rpack";
const char* const   kMatWhite = "dlvr_mark_white.mat";
const char* const   kMatRed = "dlvr_mark_red.mat";
constexpr ULONGLONG kStaleMs = 250;
constexpr ULONGLONG kPackSettleMs = 2000;

using HudUpdFn = void(__fastcall*)(void* widget);
using GetterFn = float*(__fastcall*)(void* ctl, float* out);
using SetVisibleFn = void(__fastcall*)(void* elem, bool on);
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

HudUpdFn          g_trueUpd = nullptr;
uintptr_t         g_getter = 0;          // gamedll + Gd(0x609410): the only slot-57 target we call
SetVisibleFn      g_setVisible = nullptr;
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
volatile LONG     g_hookReady = 0;       // 1 = the hook may read / hide (exports resolved, detour committed)

// ---- published by the hook (HUD thread) -> the tick (game thread) ----
struct MarkRec { void* obj; void* level; float pt[3]; int blink; int ok; };
volatile LONG     g_wLock = 0;           // writer lock: a busy writer drops its publish
volatile LONG     g_wSeq = 0;            // odd = writing
MarkRec           g_wRec[kSlots] = {};
int               g_wCount = 0;
ULONGLONG         g_wMs = 0;
// written by the tick, read by the hook: the object our quad for slot i is showing (null = none)
void* volatile    g_shownObj[kSlots] = {};
volatile LONG     g_nUpdates = 0, g_nUpdWin = 0, g_nFlatHides = 0, g_nNotHuman = 0, g_nReadFault = 0;
uintptr_t         g_notHumanVt[10] = {};
volatile LONG     g_notHumanN = 0;

// ---- game-thread state ----
volatile LONG     g_tickReady = 0;       // 0 not tried, 1 ready, -1 refused
const void*       g_crtti = nullptr;
void*             g_game = nullptr;
bool              g_packOk = false;
ULONGLONG         g_packMs = 0;
void*             g_level = nullptr;
struct Quad {
    void* obj = nullptr;                 // our IGSObject (CreateObject's return); model = obj - 40
    int id = 0;
    bool failed = false;                 // create / swap refused on this level - not retried until the level changes
    bool shown = false;
    int mat = 0;                         // 0 = the stock one, 1 = white, 2 = red
    void* target = nullptr;              // the marked object it shows
    bool blinking = false;
    ULONGLONG blinkMs = 0;
};
Quad              g_q[kSlots];
volatile LONG     g_nShow = 0, g_nBlink = 0, g_nHide = 0, g_nCreate = 0, g_nSwapFail = 0;
ULONGLONG         g_lastSummaryMs = 0, g_lastMarkMs = 0;

// ---- SEH-guarded game access (no C++ objects in these frames) ----
bool ReadPtr(uintptr_t a, uintptr_t* out)
{
    __try { *out = *reinterpret_cast<const uintptr_t*>(a); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// one pool element: its element pointer, object, blink flag, and (HumanAI only) the game's point + level. *vtOut = the object's slot-57
// target when it is NOT the getter (0 otherwise). false = a fault while reading.
bool SafeReadSlot(uintptr_t pool, int i, void** elemOut, MarkRec* r, uintptr_t* vtOut)
{
    __try {
        const uintptr_t elem = *reinterpret_cast<const uintptr_t*>(pool + 8 * static_cast<uintptr_t>(i));
        *elemOut = reinterpret_cast<void*>(elem);
        r->obj = nullptr; r->level = nullptr; r->ok = 0; r->blink = 0;
        *vtOut = 0;
        if (!elem) { return true; }
        void* obj = *reinterpret_cast<void* const*>(elem + kElemObjOff);
        r->obj = obj;
        r->blink = *reinterpret_cast<const unsigned char*>(elem + kElemBlinkOff) != 0 ? 1 : 0;
        if (!obj) { return true; }
        char* ctl = static_cast<char*>(obj) + kCtlOff;
        const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(ctl);
        const uintptr_t fn = *reinterpret_cast<const uintptr_t*>(vt + kSlot57Off);
        if (fn != g_getter) { *vtOut = *reinterpret_cast<const uintptr_t*>(obj); return true; }   // not HumanAI's getter: no call
        float pt[3] = {};
        reinterpret_cast<GetterFn>(fn)(ctl, pt);
        pt[1] += kLiftY;
        if (!std::isfinite(pt[0]) || !std::isfinite(pt[1]) || !std::isfinite(pt[2])) { return true; }
        r->pt[0] = pt[0]; r->pt[1] = pt[1]; r->pt[2] = pt[2];
        r->level = g_getLevel(static_cast<char*>(obj) + kGsoOff);
        r->ok = r->level ? 1 : 0;
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafePool(void* widget, uintptr_t* pool, uint32_t* count)
{
    __try {
        *pool = *reinterpret_cast<const uintptr_t*>(static_cast<char*>(widget) + kPoolOff);
        *count = *reinterpret_cast<const uint32_t*>(static_cast<char*>(widget) + kPoolCountOff);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeHideFlat(void* elem)
{
    __try { g_setVisible(elem, false); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// the MSVC RTTI class name of an object's primary vtable (promptquad.cpp SafeClassName)
bool SafeClassName(uintptr_t vt, char* out, size_t n)
{
    __try {
        const uintptr_t col = *reinterpret_cast<const uintptr_t*>(vt - 8);
        if (*reinterpret_cast<const uint32_t*>(col) != 1) { return false; }
        const uint32_t td = *reinterpret_cast<const uint32_t*>(col + 12);
        const uint32_t self = *reinterpret_cast<const uint32_t*>(col + 20);
        const char* nm = reinterpret_cast<const char*>(col - self + td + 16);
        size_t j = 0;
        const char* p = (nm[0] == '.' && nm[1] == '?' && nm[2] == 'A') ? nm + 4 : nm;
        while (p[j] && p[j] != '@' && j + 1 < n) { out[j] = p[j]; ++j; }
        out[j] = 0;
        return j > 0;
    }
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
bool SafeCreate(void* level, void** objOut, int* idOut, bool* idOk)
{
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

// ---- the hook (HUD job thread) ----
void NoteNotHuman(uintptr_t vt)
{
    const LONG n = InterlockedIncrement(&g_nNotHuman);
    (void)n;
    for (LONG i = 0; i < g_notHumanN && i < 10; ++i) { if (g_notHumanVt[i] == vt) { return; } }
    const LONG k = InterlockedIncrement(&g_notHumanN) - 1;
    if (k >= 10) { return; }
    g_notHumanVt[k] = vt;
    char cls[64] = {};
    if (!SafeClassName(vt, cls, sizeof(cls))) { std::snprintf(cls, sizeof(cls), "(class unreadable)"); }
    // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
    LOG("throwmarks: [THROWMARK] NOT HUMANAI (first 10 classes) - a marked \"%s\" (vtable %p): its slot 57 is not +609410, so its point "
        "is not read and its FLAT arrow stays | thread %lu", cls, reinterpret_cast<void*>(vt), GetCurrentThreadId());
}

void __fastcall ThrowMarksHudHook(void* widget)
{
    g_trueUpd(widget);
    if (g_hookReady != 1 || !widget) { return; }
    uintptr_t pool = 0;
    uint32_t count = 0;
    if (!SafePool(widget, &pool, &count) || !pool) { return; }
    const int n = count < static_cast<uint32_t>(kSlots) ? static_cast<int>(count) : kSlots;
    MarkRec rec[kSlots] = {};
    void* elem[kSlots] = {};
    for (int i = 0; i < n; ++i) {
        uintptr_t vt = 0;
        if (!SafeReadSlot(pool, i, &elem[i], &rec[i], &vt)) { InterlockedIncrement(&g_nReadFault); rec[i] = MarkRec{}; elem[i] = nullptr; continue; }
        if (vt) { NoteNotHuman(vt); }
    }
    if (InterlockedCompareExchange(&g_wLock, 1, 0) == 0) {
        InterlockedIncrement(&g_wSeq);   // odd: writing
        for (int i = 0; i < kSlots; ++i) { g_wRec[i] = i < n ? rec[i] : MarkRec{}; }
        g_wCount = n;
        g_wMs = GetTickCount64();
        InterlockedIncrement(&g_wSeq);   // even: settled
        InterlockedExchange(&g_wLock, 0);
    }
    // the flat arrow of a slot leaves the HUD only while our quad shows that same object (the game re-sets it every update)
    for (int i = 0; i < n; ++i) {
        void* shown = g_shownObj[i];
        if (elem[i] && dlvr::throwmarks::ShouldHideFlat(rec[i].obj, shown, shown != nullptr) && SafeHideFlat(elem[i])) {
            InterlockedIncrement(&g_nFlatHides);
        }
    }
    InterlockedIncrement(&g_nUpdWin);
    if (InterlockedIncrement(&g_nUpdates) == 1) {
        // [PROBE: THROWMARK] gate=none  site=FLAT  log-only=yes
        LOG("throwmarks: [THROWMARK] FIRST HUD UPDATE (logged unconditionally) - widget %p, pool %p, %u element(s) (%d read) | thread %lu",
            widget, reinterpret_cast<void*>(pool), count, n, GetCurrentThreadId());
    }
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
    else if (!Exp(en, "?SetVisible@IUIElement@@QEAAX_N@Z", &g_setVisible)) { miss = "IUIElement::SetVisible"; }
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
    if (miss) {
        InterlockedExchange(&g_tickReady, -1);
        // [PROBE: THROWMARK] gate=none  site=FLAT  log-only=yes
        LOG("throwmarks: [THROWMARK] *** REFUSED *** (logged unconditionally) - missing export %s: the marks stay on the flat HUD this session", miss);
        return false;
    }
    uintptr_t game = 0;
    if (!ReadPtr(reinterpret_cast<uintptr_t>(en) + DLVR_TM_EN_RVA(kGameRva), &game) || !game) { return false; }   // not created yet: retried
    g_game = reinterpret_cast<void*>(game);
    g_crtti = reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(gd) + DLVR_TM_GD_RVA(kModelObjRttiRva));
    if (!SafeNameIs(g_crtti, "ModelObject")) {
        InterlockedExchange(&g_tickReady, -1);
        // [PROBE: THROWMARK] gate=none  site=FLAT  log-only=yes
        LOG("throwmarks: [THROWMARK] *** REFUSED *** (logged unconditionally) - the class at gamedll +%llX is not named \"ModelObject\" (a "
            "different build): the marks stay on the flat HUD", static_cast<unsigned long long>(DLVR_TM_GD_RVA(kModelObjRttiRva)));
        return false;
    }
    g_getter = reinterpret_cast<uintptr_t>(gd) + DLVR_TM_GD_RVA(kGetterRva);
    NStr path{ nullptr, 0, 0 };
    const bool havePath = SafeFullPath(kPackName, &path);
    char shown[260] = {};
    if (havePath) { std::snprintf(shown, sizeof(shown), "%.*s", static_cast<int>(path.len < 250 ? path.len : 250), path.p); }
    bool ok = false;
    const bool called = havePath && SafeLoadPack(g_game, &path, &ok);
    g_packOk = called && ok;
    g_packMs = GetTickCount64();
    int attempts = 0;
    const bool hooked = InstallSingleGameDetour(reinterpret_cast<uintptr_t>(gd) + DLVR_TM_GD_RVA(kHudUpdRva), kHudUpdHead, sizeof(kHudUpdHead),
                                                reinterpret_cast<void*>(&ThrowMarksHudHook), reinterpret_cast<void**>(&g_trueUpd),
                                                "throwmarks HudThrowTargetIndicator +5AFD10", &attempts);
    if (hooked) { InterlockedExchange(&g_hookReady, 1); }
    InterlockedExchange(&g_tickReady, (hooked && g_packOk) ? 1 : -1);
    // [PROBE: THROWMARK] gate=none  site=FLAT  log-only=yes
    LOG("throwmarks: [THROWMARK] %s (logged unconditionally) - 15 exports resolved; IGame %p; class \"ModelObject\" (name checked); "
        "fs::full_path(\"%s\") = \"%s\"; LoadPack %s; detour gamedll +%llX %s (%d attempt(s)); slot-57 getter gamedll +%llX | thread %lu",
        (hooked && g_packOk) ? "READY" : "*** REFUSED - the marks stay on the flat HUD this session ***", g_game, kPackName,
        havePath ? shown : "*** FAULTED / EMPTY ***", !called ? "*** NOT CALLED / FAULTED ***" : ok ? "true" : "*** FALSE ***",
        static_cast<unsigned long long>(DLVR_TM_GD_RVA(kHudUpdRva)), hooked ? "COMMITTED" : "*** NOT INSTALLED (bytes differ / refused) ***",
        attempts, static_cast<unsigned long long>(DLVR_TM_GD_RVA(kGetterRva)), GetCurrentThreadId());
    return hooked && g_packOk;
}

enum Why { kWhyNoRecord = 0, kWhyStale, kWhyNoMark, kWhyNotRead, kWhyNoHead, kWhyFacing, kWhyFault, kWhySettle, kWhyCount };
LONG              g_notShown[kWhyCount] = {};   // game thread only
const char* const kWhyName[kWhyCount] = { "no HUD update yet", "the HUD update went stale (> 250 ms)",
                                          "the slot is free", "the mark's point was not read (not HumanAI / fault)",
                                          "no rendered view matrix (head)", "head straight above / below the mark",
                                          "create / swap / place failed",
                                          "the pack loaded < 2 s ago (the material swap waits)" };

void HideQuad(int i, int why, const void* mark = nullptr)
{
    Quad& q = g_q[i];
    InterlockedExchangePointer(const_cast<void**>(&g_shownObj[i]), nullptr);   // FIRST: the flat arrow is back at the next update
    if (mark != nullptr) {
        // a mark exists and is NOT shown: every one counted (the 5 s line) - whether or not it ever showed (the per-reason NOT SHOWN
        // line cut for 1.2, trace 20261213_2130)
        ++g_notShown[why];
    }
    if (q.shown) {
        if (q.obj) { SafeEnable(q.obj, false); }
        q.shown = false;
        if (InterlockedIncrement(&g_nHide) <= 40) {
            // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
            LOG("throwmarks: [THROWMARK] HIDE slot %d (first 40) - target %p: %s", i, q.target, kWhyName[why]);
        }
    }
    q.target = nullptr;
    q.blinking = false;
}
void HideAll(int why)
{
    if (why == kWhyStale) { ++g_notShown[why]; }   // counted for the 5 s line (its NOT SHOWN line cut for 1.2, trace 20261213_2130)
    for (int i = 0; i < kSlots; ++i) { HideQuad(i, why); }
}
void ForgetLevel(void* level)
{
    for (int i = 0; i < kSlots; ++i) {
        InterlockedExchangePointer(const_cast<void**>(&g_shownObj[i]), nullptr);
        g_q[i] = Quad{};   // the objects went with their level: never touched again
    }
    g_level = level;
}

// one slot's quad on g_level: created / re-found, material swapped; false = not usable this tick (*why = the reason; a failure is
// logged once)
bool EnsureQuad(int i, int wantMat, ULONGLONG now, int* why)
{
    Quad& q = g_q[i];
    *why = kWhyFault;
    if (q.failed) { return false; }
    if (q.obj) {
        bool alive = false;
        if (!SafeAlive(g_level, q.obj, q.id, &alive) || !alive) { q.obj = nullptr; q.shown = false; q.mat = 0; }
    }
    if (!q.obj) {
        void* obj = nullptr;
        int id = 0;
        bool idOk = false;
        const bool called = SafeCreate(g_level, &obj, &id, &idOk);
        const LONG n = InterlockedIncrement(&g_nCreate);
        if (!called || !obj || !idOk) { q.failed = true; } else { q.obj = obj; q.id = id; }
        // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
        LOG("throwmarks: [THROWMARK] %s (logged unconditionally, #%ld) - slot %d, level %p: CreateObject(ModelObject) %s -> object %p, id %d %s",
            q.obj ? "QUAD CREATED" : "*** QUAD NOT CREATED - this slot's mark stays flat on this level ***", n, i, g_level,
            called ? "returned" : "FAULTED", obj, id, idOk ? "(FindObjectByID hands it back)" : "*** FindObjectByID does NOT hand it back ***");
        if (!q.obj) { return false; }
    }
    if (q.mat != wantMat) {
        if (now - g_packMs < kPackSettleMs) { *why = kWhySettle; return false; }   // the pack's registration timing is not read (promptquad's 2 s)
        const char* mat = wantMat == 2 ? kMatRed : kMatWhite;
        bool ok = false;
        const bool called = SafeReplace(q.obj, mat, &ok);
        if (!called || !ok) {
            q.failed = true;
            const LONG n = InterlockedIncrement(&g_nSwapFail);
            // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
            LOG("throwmarks: [THROWMARK] *** SWAP FAILED (#%ld) - ReplaceMaterial(\"*\" -> \"%s\") on slot %d's object %p %s: this slot's mark "
                "stays flat on this level ***", n, mat, i, q.obj, !called ? "FAULTED" : "returned FALSE");
            return false;
        }
        q.mat = wantMat;
    }
    return true;
}

}  // namespace

void ThrowMarksTick()
{
    if (!TickReady()) { return; }
    MarkRec rec[kSlots] = {};
    ULONGLONG ms = 0;
    const LONG s1 = g_wSeq;
    if (s1 & 1) { return; }   // being written: next tick
    for (int i = 0; i < kSlots; ++i) { rec[i] = g_wRec[i]; }
    ms = g_wMs;
    if (g_wSeq != s1) { return; }   // torn: next tick
    const ULONGLONG now = GetTickCount64();
    if (ms == 0) { HideAll(kWhyNoRecord); return; }
    if (now - ms > kStaleMs) { HideAll(kWhyStale); return; }
    float vm[12] = {};
    unsigned age = 0;
    const bool haveHead = CamHookGetRenderedViewMatrix(vm, &age);
    const float head[3] = { vm[3], vm[7], vm[11] };
    float size = ThrowMarkSizeDeg;
    if (!(size >= 0.5f)) { size = 0.5f; }
    if (size > 5.0f) { size = 5.0f; }
    for (int i = 0; i < kSlots; ++i) {
        const MarkRec& r = rec[i];
        if (!r.obj) { HideQuad(i, kWhyNoMark); continue; }
        g_lastMarkMs = now;
        if (!r.ok) { HideQuad(i, kWhyNotRead, r.obj); continue; }
        if (!haveHead) { HideQuad(i, kWhyNoHead, r.obj); continue; }
        if (r.level != g_level) { ForgetLevel(r.level); }
        Quad& q = g_q[i];
        if (q.target != r.obj) { q.target = r.obj; q.blinking = false; }
        if (r.blink && !q.blinking) {
            q.blinking = true;
            q.blinkMs = now;
            if (InterlockedIncrement(&g_nBlink) <= 40) {
                // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
                LOG("throwmarks: [THROWMARK] BLINK slot %d (first 40) - target %p: the game started RetainWarningBlink", i, r.obj);
            }
        }
        if (!r.blink) { q.blinking = false; }
        const throwmarks::Blink b = q.blinking ? throwmarks::BlinkAt(static_cast<double>(now - q.blinkMs) / 1000.0) : throwmarks::Blink{ 1.0f, false };
        int whyNot = kWhyFault;
        if (!EnsureQuad(i, b.red ? 2 : 1, now, &whyNot)) { HideQuad(i, whyNot, r.obj); continue; }
        const float dx = r.pt[0] - head[0], dy = r.pt[1] - head[1], dz = r.pt[2] - head[2];
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float sizeM = throwmarks::QuadSizeM(dist, size) * b.scale;
        float m[12] = {};
        if (!throwmarks::FacingMatrix(r.pt, head, sizeM, m)) { HideQuad(i, kWhyFacing, r.obj); continue; }
        if (!SafePlace(q.obj, m)) { q.failed = true; HideQuad(i, kWhyFault, r.obj); continue; }
        if (!q.shown) {
            SafeEnable(q.obj, true);
            q.shown = true;
            if (InterlockedIncrement(&g_nShow) <= 40) {
                // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
                LOG("throwmarks: [THROWMARK] SHOW slot %d (first 40) - target %p at %.2f %.2f %.2f, %.1f m from the head, quad %.3f m (%.2f deg), "
                    "material %s", i, r.obj, r.pt[0], r.pt[1], r.pt[2], dist, sizeM, size, q.mat == 2 ? kMatRed : kMatWhite);
            }
        }
        InterlockedExchangePointer(const_cast<void**>(&g_shownObj[i]), r.obj);   // placed AND shown: the hook may hide its flat arrow
    }
    if (now - g_lastSummaryMs >= 5000 && now - g_lastMarkMs < 5000) {
        g_lastSummaryMs = now;
        int shownN = 0;
        for (int i = 0; i < kSlots; ++i) { if (g_q[i].shown) { ++shownN; } }
        // [PROBE: THROWMARK] gate=none  site=HEADSET  log-only=yes
        LOG("throwmarks: [THROWMARK] 5 s - shown now %d | flat arrows hidden %ld, HUD updates %ld, not-HumanAI marks %ld, read faults %ld | "
            "not shown (ticks x marks, cumulative): not read %ld, no head %ld, facing %ld, fault %ld, pack settling %ld, stale %ld",
            shownN, InterlockedExchange(&g_nFlatHides, 0), InterlockedExchange(&g_nUpdWin, 0), g_nNotHuman, g_nReadFault,
            g_notShown[kWhyNotRead], g_notShown[kWhyNoHead], g_notShown[kWhyFacing], g_notShown[kWhyFault], g_notShown[kWhySettle], g_notShown[kWhyStale]);
    }
}

}  // namespace dlvr
