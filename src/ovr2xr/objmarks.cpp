// objmarks.cpp - see objmarks.h. Plan docs/superpowers/plans/2026-12-10-quest-objective-markers-at-depth.md Task 4; trace
// docs/traces/20261210_1600_objective_markers_at_depth.md. Facts (OUR gamedll 97046bba / engine e9fbfc2c / rd3d11, set-aside ==
// deployed): ENGINE_ARCHITECTURE HUD / UI -> "THE QUEST OBJECTIVE MARKER - Hud3dObjective" (the component, its timer, the two lists,
// the element update +500F80, the projector +556580, the per-location update +76EF50, the icon table, the prologues, SetScale / GetColor)
// and "A MATERIAL's DEPTH TEST" (our dim material's behind-only pass state); throwmarks.cpp (the quad recipe, the pack load, the 2 s
// settle, facing + constant size - verified in RUN TM1).
//
// WHAT IT DOES:
//   - ObjMarksPlaceHook (HUD job thread): a detour on gamedll +500F80 (Hud3dObjectiveElement::Update - one element placed). Sets a
//     thread-local mark, runs the ORIGINAL unchanged, clears the mark. The projector hook filled the mark with the world point the game
//     projected. Then: the element's location (+40), its icon name from the game's own location table (row = loc +112, column = loc
//     +116, row flag 0x2000 - +500F80's own rule), the colour the game just set on I_Icon (GetColor, logged only); UPSERTED by element
//     into a 16-entry record (seqlock + writer lock). Then, for an element our quads show (g_shownElem / g_shownLoc, set by the tick):
//     IUIElement::SetScale(element, 0) - +500F80 re-sets the scale on every call, so the hide lapses by itself.
//   - ObjMarksProjHook (any HUD thread; +556580 has 12 callers): one thread-local read; copies its point argument ONLY inside our place
//     hook and only the first time. Always runs the original, its result returned unchanged.
//   - ObjMarksLocHook (+76EF50, each location's update, which registers the location with Hud3dObjective): after the original, a
//     location in the component's NORMAL list (+96 / count +104), not forced (+97 & 4), seen for the first time on this level (SeenSet,
//     SRW-locked - the thread is not read statically) stamps "new objective" (g_newObjMs).
//   - ObjMarksTick (game thread): exports + pack + detours once; then per tick: the level (published for the location hook), the timer
//     hold (HoldTimer: a new objective's 11 s of SHOWN time - NewObjHold, trace 20261210_1600_objmarks_newobj_hold - held until then, given
//     up 2 min after it arrived; >= 1 s with ui_objmark_always; never lowers the game's value), the published record ->
//     up to 8 quad pairs (bright = in front only, dim = behind only), placed at the point facing the head at a constant apparent size.
//     Every hide path clears g_shownElem[k] FIRST - an element is never left with neither marker.
// THREADS: the place / project hooks run on the game's UI job threads (INV-725); the location hook's thread is logged at its first call.
//   The tick runs on the game thread only and owns every quad. g_shownElem / g_shownLoc / g_levelPub are the only things the hooks read
//   from the tick; g_newObjMs and the record are the only things the tick reads from the hooks.
#include "objmarks.h"
#include "objmarks_logic.h"
#include "throwmarks_logic.h"   // QuadSizeM / FacingMatrix - the throw marks' verified size and facing

#include "boneblend.h"     // InstallSingleGameDetour - the shared verify / suspend / commit path
#include "camhook.h"       // CamHookGetRenderedViewMatrix - the head position (translation of the rendered view)
#include "cheats_game.h"   // cheatgame::LocalPlayer / ReadPtr / ReadF32 / WriteF32 - guarded game reads

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../common/log.h"

#define LOG(...) ::dlvr::LogTo("dlvr_ovr2xr.log", __VA_ARGS__)

// The Epic (EGL) build: every fixed rva is on tools/egl_allowlist.tsv (+500F80 / +556580 / +76EF50 / +772660 added for this, trace
// 20261210_1600; the HUD manager 0x1C16358, the ModelObject CRTTI and the IGame* global are earlier rows).
#if __has_include("../common/buildrva.h")
#include "../common/buildrva.h"
#define DLVR_OM_GD_RVA(rva) ::dlvr::buildrva::Gd(rva)
#define DLVR_OM_EN_RVA(rva) ::dlvr::buildrva::Eng(rva)
#else
#define DLVR_OM_GD_RVA(rva) (rva)
#define DLVR_OM_EN_RVA(rva) (rva)
#endif

namespace dlvr {

// [DEP: ui_objmark_always] required-for=the objective markers shown ALL the time (the component's timer held at >= 1 s), not only on
//      Survivor Sense / a new objective. tree=PROBE-ONLY (a feature switch; off = the game's own timing + the new-objective 11 s).
//      Jay's call (Tier C) - compiled OFF. LIVE: read every tick.
bool ObjMarkAlways = false;
// [DEP: ui_objmark_size] required-for=the markers' apparent size (ObjMarkSizeDeg), degrees the icon spans at any distance. tree=PROBE-ONLY
//      (tuning). Tier D: 1.4 = Jay's tuned value (2026-12-10 after RUN OM2: "1.4 (round yours)" - his slider 1.415; 2.0 was the plan's
//      first cut). LIVE: read every tick.
float ObjMarkSizeDeg = 1.4f;

namespace {

struct NStr { const char* p; uint32_t len; uint32_t cap; };   // ttl::string_base<char> (as promptquad.cpp)

// ---- offsets (OUR gamedll; ENGINE_ARCHITECTURE "THE QUEST OBJECTIVE MARKER") ----
constexpr uintptr_t kHudMgrRva = 0x1C16358;    // qword_181C16358 = the HUD manager (INV-570)
constexpr size_t    kCompOff = 1136;           // [HUD manager] + 1136 = Hud3dObjective
constexpr size_t    kTimerOff = 88;            // component: float time left (ctor -1.0; Survivor Sense 11.0)
constexpr size_t    kLocListOff = 96;          // component: location* array, normal list (+7710E0)
constexpr size_t    kLocCountOff = 104;        // component: u32 count
constexpr size_t    kElemLocOff = 40;          // element: the location (null = free)
constexpr size_t    kElemIconOff = 48;         // element: I_Icon (IUIElementView*)
constexpr size_t    kLocForcedByteOff = 97;    // location: byte, & 4 = forced (always shown)
constexpr size_t    kLocTypeOff = 112;         // location: int, the table row
constexpr size_t    kLocCatOff = 116;          // location: int, the column (category)
constexpr size_t    kRowSize = 224;            // table row (+500F80: v44[28 * type])
constexpr size_t    kRowStrOff = 24;           // row + 24 + 16 x category = the icon's ttl string
constexpr size_t    kRowFlagOff = 240;         // row + 240 = flags qword (v44[28 * type + 30])
constexpr uint64_t  kRowDefined = 0x2000;      // "defined by a LocationDef" - +500F80 uses the row's icon only then
constexpr int       kMaxType = 0x97;           // +500F80: (unsigned)type <= 0x97
constexpr int       kMaxCat = 13;              // (240 - 24) / 16 columns before the flags
constexpr uint32_t  kMaxLocScan = 4096;        // a larger count is a bad read
constexpr uintptr_t kPlaceRva = 0x500F80;      // Hud3dObjectiveElement::Update (EGL by egl_rva_table.py)
constexpr uintptr_t kProjRva = 0x556580;       // the world-to-HUD projector (12 callers)
constexpr uintptr_t kLocUpdRva = 0x76EF50;     // each location's update (ends with +7710E0 register)
constexpr uintptr_t kTableRva = 0x772660;      // the location table getter (a magic static; +500F80 calls it first)
const unsigned char kPlaceHead[15] = { 0x48, 0x8B, 0xC4, 0xF3, 0x0F, 0x11, 0x58, 0x20, 0x55, 0x53, 0x57, 0x48, 0x8D, 0x68, 0xB8 };
const unsigned char kProjHead[16] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x81, 0xEC, 0xE0, 0x00, 0x00, 0x00, 0x49, 0x8B, 0xF8 };
const unsigned char kLocUpdHead[15] = { 0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54 };
constexpr int       kRecs = 16;                // published elements (upsert by element)
constexpr int       kPairs = objmarks::kMaxMarkers;   // 8 markers = 16 quads
constexpr ULONGLONG kStaleMs = 250;            // an entry not re-published for 250 ms is gone (ShowDecision's 0.25 s)
// ---- the prompt's spawn recipe (promptquad.cpp / throwmarks.cpp, verified) ----
constexpr size_t    kGsoOff = 40;              // object / PlayerDI + 40 = IGSObject
constexpr size_t    kCtlOff = 24;              // model + 24 = IControlObject
constexpr size_t    kLevelGsoOff = 16;
constexpr size_t    kRttiNameOff = 152;
constexpr uintptr_t kModelObjRttiRva = 0x1CC50C0;
constexpr uintptr_t kGameRva = 0xA3F3B8;
constexpr int       kFlagClear = 40;
// 0x04 NO_ANIMATION (the game's recipe) | 0x80 IGNORE_OCCLUDERS: the engine then keeps the quads on the grid's level-3 list, which the
// scene walk frustum-tests only - no raster occlusion per cell (+292F60) or per object (+151F50). Without it the dim "behind walls" quad
// is exactly what the raster test culls, and it blinked out while the head turned (RUN OM3; trace 20261210_1655, ENGINE_ARCH 1.4).
constexpr int       kFlagSet = 0x84;
constexpr int       kFlagIgnoreOccluders = 0x80;
const char* const   kMesh = "cleansing_door_b.msh";
const char* const   kPackName = "dlvr_objmarks_PC.rpack";
constexpr ULONGLONG kPackSettleMs = 2000;

// the icons that have a bright + dim image in our pack (tools/objmark_compose.py; dlvr_obj_<icon>.mat / dlvr_obj_<icon>_dim.mat)
const char* const kIcons[] = {
#include "objmarks_icons.inc"
};
constexpr int kIconCount = static_cast<int>(sizeof(kIcons) / sizeof(kIcons[0]));

using PlaceFn = void(__fastcall*)(void* elem, float* cam, void* baseCam, float timeLeft);
using ProjFn = void*(__fastcall*)(void* out, const float* point, void* baseCam);
using LocUpdFn = void(__fastcall*)(void* loc, float* a2, void* a3, char a4, float a5);
using TableFn = const unsigned char*(__fastcall*)();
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

PlaceFn           g_truePlace = nullptr;
ProjFn            g_trueProj = nullptr;
LocUpdFn          g_trueLocUpd = nullptr;
TableFn           g_table = nullptr;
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
GetFlagsFn        g_getFlags = nullptr;        // OPTIONAL (not in TickReady's required list): the QUAD CREATED line's flags read-back
uintptr_t         g_hudMgrAddr = 0;        // gamedll + Gd(0x1C16358)
volatile LONG     g_hookReady = 0;         // 1 = all three detours committed and every export resolved: the hooks may act

// ---- the place hook's thread-local mark, filled by the project hook (same thread, inside the original) ----
struct PlaceMark { int on; int got; float pt[3]; };
__declspec(thread) PlaceMark t_mark = {};

// ---- published by the place hook (UI job threads) -> the tick (game thread) ----
struct ElemRec {
    void* elem; void* loc; float pt[3]; int got; int forced; int iconOk; char icon[64]; float col[3]; int colOk; ULONGLONG ms;
};
volatile LONG     g_wLock = 0;             // writer lock: a busy writer drops its publish (counted)
volatile LONG     g_wSeq = 0;              // odd = writing
ElemRec           g_wRec[kRecs] = {};
// written by the tick, read by the place hook: the element (and its location) pair k's quads are showing (null = none)
void* volatile    g_shownElem[kPairs] = {};
void* volatile    g_shownLoc[kPairs] = {};
// written by the tick, read by the location hook: the player's level (the seen-set's key)
void* volatile    g_levelPub = nullptr;
// written by the location hook, read by the tick: GetTickCount64 of the last new objective (0 = none yet)
volatile LONG64   g_newObjMs = 0;
SRWLOCK           g_seenLock = SRWLOCK_INIT;
objmarks::SeenSet g_seen;                  // under g_seenLock
volatile LONG     g_nPlace = 0, g_nPlaceWin = 0, g_nProjFirst = 0, g_nLocCalls = 0, g_nNewObj = 0, g_nFlatHides = 0;
volatile LONG     g_nDropBusy = 0, g_nDropFull = 0, g_nNoPoint = 0, g_nReadFault = 0, g_nLocFault = 0;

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
    int mat = -1;                          // the icon index whose material it has (-1 = the stock one)
};
struct Pair {
    Quad q[2];                             // [0] bright (in front only), [1] dim (behind only)
    bool shown = false;
    void* elem = nullptr;
    void* loc = nullptr;
};
Pair              g_pair[kPairs];
LONG              g_nCreate = 0, g_nSwapFail = 0, g_nTimerWrites = 0;
LONG              g_timerFirst[2] = {};    // first write logged per cause: [0] new objective, [1] always
// the new-objective hold (trace 20261210_1600_objmarks_newobj_hold): counts SHOWN time only
objmarks::NewObjHold g_hold;
LONG64            g_holdStamp = 0;         // the last g_newObjMs taken as an arrival
ULONGLONG         g_holdLastMs = 0;        // the previous tick's time (the step)
bool              g_shownAnyPrev = false;  // a pair of ours was shown at the end of the previous complete tick
LONG              g_holdLogs = 0;
char              g_noIconBuf[32][64] = {};   // the distinct icon names with no image of ours (logged once each)
int               g_noIconN = 0;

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
void SafeCopyPoint(const float* pt, PlaceMark* m)
{
    __try { m->pt[0] = pt[0]; m->pt[1] = pt[1]; m->pt[2] = pt[2]; m->got = 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { m->got = 0; }
}
// the component (null when the HUD manager or the component is not there)
bool SafeComp(uintptr_t* comp)
{
    __try {
        *comp = 0;
        const uintptr_t mgr = *reinterpret_cast<const uintptr_t*>(g_hudMgrAddr);
        if (!mgr) { return true; }
        *comp = *reinterpret_cast<const uintptr_t*>(mgr + kCompOff);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// one element's location, icon name (the game's own table rule) and the colour the game set on I_Icon this call
bool SafeReadElem(void* elem, ElemRec* r)
{
    __try {
        r->loc = *reinterpret_cast<void* const*>(static_cast<char*>(elem) + kElemLocOff);
        r->iconOk = 0; r->icon[0] = 0; r->colOk = 0; r->forced = 0;
        if (!r->loc) { return true; }
        const char* loc = static_cast<const char*>(r->loc);
        r->forced = (*reinterpret_cast<const unsigned char*>(loc + kLocForcedByteOff) & 4) ? 1 : 0;
        const int type = *reinterpret_cast<const int*>(loc + kLocTypeOff);
        const int cat = *reinterpret_cast<const int*>(loc + kLocCatOff);
        const unsigned char* table = g_table();
        if (table && static_cast<unsigned>(type) <= static_cast<unsigned>(kMaxType) && cat >= 0 && cat < kMaxCat) {
            const unsigned char* row = table + kRowSize * static_cast<size_t>(type);
            const uint64_t flags = *reinterpret_cast<const uint64_t*>(row + kRowFlagOff);
            if (flags & kRowDefined) {
                const NStr* s = reinterpret_cast<const NStr*>(row + kRowStrOff + 16 * static_cast<size_t>(cat));
                if (s->p && s->len > 0 && s->len < sizeof(r->icon)) {
                    std::memcpy(r->icon, s->p, s->len);
                    r->icon[s->len] = 0;
                    r->iconOk = 1;
                }
            }
        }
        void* icon = *reinterpret_cast<void* const*>(static_cast<char*>(elem) + kElemIconOff);
        if (icon) {
            float c[4] = {};
            g_getColor(icon, c);
            r->col[0] = c[0]; r->col[1] = c[1]; r->col[2] = c[2];
            r->colOk = 1;
        }
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// a location's icon name by the SAME table rule as SafeReadElem (row = loc +112, column = loc +116, row flag 0x2000); false = no row
// icon / fault (trace 20261210_1850: the location hook's chase-trap / safehouse test - SafeReadElem itself is untouched)
bool SafeLocIcon(const void* loc, char* out, size_t cap)
{
    __try {
        out[0] = 0;
        const char* l = static_cast<const char*>(loc);
        const int type = *reinterpret_cast<const int*>(l + kLocTypeOff);
        const int cat = *reinterpret_cast<const int*>(l + kLocCatOff);
        const unsigned char* table = g_table();
        if (!table || static_cast<unsigned>(type) > static_cast<unsigned>(kMaxType) || cat < 0 || cat >= kMaxCat) { return false; }
        const unsigned char* row = table + kRowSize * static_cast<size_t>(type);
        if (!(*reinterpret_cast<const uint64_t*>(row + kRowFlagOff) & kRowDefined)) { return false; }
        const NStr* s = reinterpret_cast<const NStr*>(row + kRowStrOff + 16 * static_cast<size_t>(cat));
        if (!s->p || s->len == 0 || s->len >= cap) { return false; }
        std::memcpy(out, s->p, s->len);
        out[s->len] = 0;
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}
bool SafeSetScale(void* elem, float s)
{
    __try { g_setScale(elem, s); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeIsVisible(uintptr_t comp, bool* vis)
{
    __try { *vis = g_isVisible(reinterpret_cast<const void*>(comp)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// is loc in the component's NORMAL list? (the scan +7710E0 itself makes)
bool SafeInNormalList(uintptr_t comp, const void* loc, bool* in, bool* forced)
{
    __try {
        *in = false;
        *forced = (*(static_cast<const unsigned char*>(loc) + kLocForcedByteOff) & 4) != 0;
        if (*forced) { return true; }
        const uintptr_t list = *reinterpret_cast<const uintptr_t*>(comp + kLocListOff);
        const uint32_t n = *reinterpret_cast<const uint32_t*>(comp + kLocCountOff);
        if (!list || n > kMaxLocScan) { return true; }
        for (uint32_t i = 0; i < n; ++i) {
            if (*reinterpret_cast<const void* const*>(list + 8 * static_cast<uintptr_t>(i)) == loc) { *in = true; return true; }
        }
        return true;
    }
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

int IconIndex(const char* name)
{
    for (int i = 0; i < kIconCount; ++i) { if (std::strcmp(kIcons[i], name) == 0) { return i; } }
    return -1;
}

// ---- the hooks ----
void* __fastcall ObjMarksProjHook(void* out, const float* point, void* baseCam)
{
    PlaceMark& m = t_mark;
    if (m.on && !m.got && point) {
        SafeCopyPoint(point, &m);
        if (m.got && InterlockedIncrement(&g_nProjFirst) == 1) {
            // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
            LOG("objmarks: [OBJMARK] FIRST POINT (logged unconditionally) - the projector was handed %.2f %.2f %.2f inside the element "
                "update | thread %lu", m.pt[0], m.pt[1], m.pt[2], GetCurrentThreadId());
        }
    }
    return g_trueProj(out, point, baseCam);
}

void Publish(const ElemRec& r)
{
    if (InterlockedCompareExchange(&g_wLock, 1, 0) != 0) { InterlockedIncrement(&g_nDropBusy); return; }
    int at = -1, empty = -1, stale = -1;
    for (int i = 0; i < kRecs; ++i) {
        if (g_wRec[i].elem == r.elem) { at = i; break; }
        if (!g_wRec[i].elem) { if (empty < 0) { empty = i; } }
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

void __fastcall ObjMarksPlaceHook(void* elem, float* cam, void* baseCam, float timeLeft)
{
    if (g_hookReady != 1 || !elem) { g_truePlace(elem, cam, baseCam, timeLeft); return; }
    PlaceMark& m = t_mark;
    m.on = 1;
    m.got = 0;
    g_truePlace(elem, cam, baseCam, timeLeft);
    m.on = 0;
    ElemRec r = {};
    r.elem = elem;
    r.ms = GetTickCount64();
    if (!SafeReadElem(elem, &r)) { InterlockedIncrement(&g_nReadFault); return; }
    if (!r.loc) { return; }
    r.got = m.got;
    if (m.got) {
        r.pt[0] = m.pt[0]; r.pt[1] = m.pt[1]; r.pt[2] = m.pt[2];
        if (!std::isfinite(r.pt[0]) || !std::isfinite(r.pt[1]) || !std::isfinite(r.pt[2])) { r.got = 0; }
    }
    if (!r.got) { InterlockedIncrement(&g_nNoPoint); }
    Publish(r);
    // the flat marker of an element leaves the HUD only while our quads show that same element at that same location
    for (int k = 0; k < kPairs; ++k) {
        if (g_shownElem[k] == elem && g_shownLoc[k] == r.loc) {
            if (SafeSetScale(elem, 0.0f)) { InterlockedIncrement(&g_nFlatHides); }
            break;
        }
    }
    InterlockedIncrement(&g_nPlaceWin);
    if (InterlockedIncrement(&g_nPlace) == 1) {
        // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
        LOG("objmarks: [OBJMARK] FIRST ELEMENT UPDATE (logged unconditionally) - element %p, location %p (%s), time left %.2f, point %s "
            "%.2f %.2f %.2f, icon \"%s\"%s, colour %s %.2f %.2f %.2f | thread %lu", elem, r.loc, r.forced ? "forced" : "normal", timeLeft,
            r.got ? "copied" : "*** NOT COPIED ***", r.pt[0], r.pt[1], r.pt[2], r.icon, r.iconOk ? "" : " *** NO ROW ICON ***",
            r.colOk ? "read" : "*** not read ***", r.col[0], r.col[1], r.col[2], GetCurrentThreadId());
    }
}

void __fastcall ObjMarksLocHook(void* loc, float* a2, void* a3, char a4, float a5)
{
    g_trueLocUpd(loc, a2, a3, a4, a5);
    if (g_hookReady != 1 || !loc) { return; }
    const LONG calls = InterlockedIncrement(&g_nLocCalls);
    uintptr_t comp = 0;
    bool in = false, forced = false;
    if (!SafeComp(&comp)) { InterlockedIncrement(&g_nLocFault); return; }
    if (comp && !SafeInNormalList(comp, loc, &in, &forced)) { InterlockedIncrement(&g_nLocFault); return; }
    if (calls == 1) {
        // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
        LOG("objmarks: [OBJMARK] FIRST LOCATION UPDATE (logged unconditionally) - location %p, component %p, in the normal list %s, "
            "forced %s | thread %lu (the location update's thread is not read statically - the seen-set is locked)", loc,
            reinterpret_cast<void*>(comp), in ? "yes" : "no", forced ? "yes" : "no", GetCurrentThreadId());
    }
    if (!in) { return; }
    void* level = g_levelPub;
    if (!level) { return; }   // no level published yet: not recorded (the next update records it)
    AcquireSRWLockExclusive(&g_seenLock);
    const bool first = g_seen.FirstTime(loc, level);
    const size_t n = g_seen.Size();
    ReleaseSRWLockExclusive(&g_seenLock);
    if (!first) { return; }
    // a chase trap / safehouse is not an objective: no hold - it shows when the game shows it (Survivor Sense). Trace 20261210_1850.
    char icon[64] = {};
    const bool iconOk = SafeLocIcon(loc, icon, sizeof(icon));
    if (iconOk && objmarks::IsChaseIcon(icon)) { return; }   // its NOT A NEW OBJECTIVE line cut for 1.2 (trace 20261213_2130)
    const ULONGLONG now = GetTickCount64();
    InterlockedExchange64(&g_newObjMs, static_cast<LONG64>(now));
    if (InterlockedIncrement(&g_nNewObj) <= 40) {
        // [PROBE: OBJMARK] gate=none  site=HEADSET  log-only=yes
        LOG("objmarks: [OBJMARK] NEW OBJECTIVE (first 40) - location %p (icon \"%s\") registered in the normal list for the first time on "
            "level %p (seen %zu): shown for 11 s | thread %lu", loc, iconOk ? icon : "(no row icon)", level, n, GetCurrentThreadId());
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
        // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
        LOG("objmarks: [OBJMARK] *** REFUSED *** (logged unconditionally) - missing export %s: the objective markers stay on the flat HUD "
            "this session", miss);
        return false;
    }
    uintptr_t game = 0;
    if (!ReadPtr(reinterpret_cast<uintptr_t>(en) + DLVR_OM_EN_RVA(kGameRva), &game) || !game) { return false; }   // not created yet: retried
    g_game = reinterpret_cast<void*>(game);
    g_crtti = reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(gd) + DLVR_OM_GD_RVA(kModelObjRttiRva));
    if (!SafeNameIs(g_crtti, "ModelObject")) {
        InterlockedExchange(&g_tickReady, -1);
        // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
        LOG("objmarks: [OBJMARK] *** REFUSED *** (logged unconditionally) - the class at gamedll +%llX is not named \"ModelObject\" (a "
            "different build): the objective markers stay on the flat HUD", static_cast<unsigned long long>(DLVR_OM_GD_RVA(kModelObjRttiRva)));
        return false;
    }
    const uintptr_t gdb = reinterpret_cast<uintptr_t>(gd);
    g_hudMgrAddr = gdb + DLVR_OM_GD_RVA(kHudMgrRva);
    g_table = reinterpret_cast<TableFn>(gdb + DLVR_OM_GD_RVA(kTableRva));
    NStr path{ nullptr, 0, 0 };
    const bool havePath = SafeFullPath(kPackName, &path);
    char shown[260] = {};
    if (havePath) { std::snprintf(shown, sizeof(shown), "%.*s", static_cast<int>(path.len < 250 ? path.len : 250), path.p); }
    bool ok = false;
    const bool called = havePath && SafeLoadPack(g_game, &path, &ok);
    g_packOk = called && ok;
    g_packMs = GetTickCount64();
    // ALL OR NONE: every prologue is compared before any detour goes in (a mismatch installs nothing). Should a commit still fail part
    // way, the hooks already in only pass through - g_hookReady stays 0 unless all three committed.
    struct Site { uintptr_t rva; const unsigned char* head; size_t n; void* repl; void** trueOut; const char* name; bool match; bool hooked; int attempts; };
    Site sites[3] = {
        { kPlaceRva, kPlaceHead, sizeof(kPlaceHead), reinterpret_cast<void*>(&ObjMarksPlaceHook), reinterpret_cast<void**>(&g_truePlace),
          "objmarks Hud3dObjectiveElement::Update +500F80", false, false, 0 },
        { kProjRva, kProjHead, sizeof(kProjHead), reinterpret_cast<void*>(&ObjMarksProjHook), reinterpret_cast<void**>(&g_trueProj),
          "objmarks projector +556580", false, false, 0 },
        { kLocUpdRva, kLocUpdHead, sizeof(kLocUpdHead), reinterpret_cast<void*>(&ObjMarksLocHook), reinterpret_cast<void**>(&g_trueLocUpd),
          "objmarks location update +76EF50", false, false, 0 },
    };
    bool allMatch = g_packOk;
    for (Site& s : sites) {
        bool m = false;
        s.match = SafeHeadsMatch(gdb + DLVR_OM_GD_RVA(s.rva), s.head, s.n, &m) && m;
        allMatch = allMatch && s.match;
    }
    bool allHooked = allMatch;
    if (allMatch) {
        for (Site& s : sites) {
            s.hooked = InstallSingleGameDetour(gdb + DLVR_OM_GD_RVA(s.rva), s.head, s.n, s.repl, s.trueOut, s.name, &s.attempts);
            allHooked = allHooked && s.hooked;
            if (!s.hooked) { break; }
        }
    }
    if (allHooked) { InterlockedExchange(&g_hookReady, 1); }
    InterlockedExchange(&g_tickReady, allHooked ? 1 : -1);
    // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
    LOG("objmarks: [OBJMARK] %s (logged unconditionally) - 17 exports resolved; IGame %p; class \"ModelObject\" (name checked); "
        "fs::full_path(\"%s\") = \"%s\"; LoadPack %s; %d icon images; HUD manager gamedll +%llX, table getter +%llX | thread %lu",
        allHooked ? "READY" : "*** REFUSED - the objective markers stay on the flat HUD this session ***", g_game, kPackName,
        havePath ? shown : "*** FAULTED / EMPTY ***", !called ? "*** NOT CALLED / FAULTED ***" : ok ? "true" : "*** FALSE ***", kIconCount,
        static_cast<unsigned long long>(DLVR_OM_GD_RVA(kHudMgrRva)), static_cast<unsigned long long>(DLVR_OM_GD_RVA(kTableRva)),
        GetCurrentThreadId());
    for (const Site& s : sites) {
        // [PROBE: OBJMARK] gate=none  site=FLAT  log-only=yes
        LOG("objmarks: [OBJMARK] DETOUR %s at gamedll +%llX: prologue %s, %s (%d attempt(s))", s.name,
            static_cast<unsigned long long>(DLVR_OM_GD_RVA(s.rva)), s.match ? "matches" : "*** DIFFERS / UNREADABLE ***",
            s.hooked ? "COMMITTED" : (allMatch && g_packOk ? "*** NOT INSTALLED ***" : "not installed (all or none)"), s.attempts);
    }
    return allHooked;
}

enum WhyIx { kWhyShow = 0, kWhyNoIcon, kWhyStale, kWhyCompHidden, kWhyNoPoint, kWhyOverMax, kWhyDegenerate, kWhyNoHead, kWhyFault,
             kWhySettle, kWhyCount };
LONG              g_notShown[kWhyCount] = {};   // game thread only
const char* const kWhyName[kWhyCount] = { "shown", "no image of ours for its icon (or no row icon)", "the game stopped placing it (> 250 ms)",
                                          "the game hides the component", "no world point copied", "more than 8 markers",
                                          "head straight above / below the marker", "no rendered view matrix (head)",
                                          "create / swap / place failed", "the pack loaded < 2 s ago (the material swap waits)" };
int WhyOf(objmarks::Why w)
{
    switch (w) {
    case objmarks::Why::Show: return kWhyShow;
    case objmarks::Why::NoIcon: return kWhyNoIcon;
    case objmarks::Why::Stale: return kWhyStale;
    case objmarks::Why::CompHidden: return kWhyCompHidden;
    case objmarks::Why::NoPoint: return kWhyNoPoint;
    case objmarks::Why::OverMax: return kWhyOverMax;
    case objmarks::Why::Degenerate: return kWhyDegenerate;
    }
    return kWhyFault;
}

// touch = our quads' level is the player's level now: only then are they touched (each re-found by id first). With no level (a load /
// a menu) the flat marker comes back at once but p.shown stays, so the first tick with the level hides the quads - or ForgetLevel drops
// them with a new level, never touching an object of a level that may be gone.
void HidePair(int k, int why, bool touch)
{
    Pair& p = g_pair[k];
    InterlockedExchangePointer(const_cast<void**>(&g_shownElem[k]), nullptr);   // FIRST: the flat marker is back at the next update
    InterlockedExchangePointer(const_cast<void**>(&g_shownLoc[k]), nullptr);
    if (p.shown && touch) {
        for (Quad& q : p.q) {
            bool alive = false;
            if (q.obj && SafeAlive(g_level, q.obj, q.id, &alive) && alive) { SafeEnable(q.obj, false); }
        }
        p.shown = false;   // its HIDE line cut for 1.2 (trace 20261213_2130)
    }
    if (!p.shown) {
        p.elem = nullptr;
        p.loc = nullptr;
    }
}
void ForgetLevel(void* level)
{
    for (int k = 0; k < kPairs; ++k) {
        InterlockedExchangePointer(const_cast<void**>(&g_shownElem[k]), nullptr);
        InterlockedExchangePointer(const_cast<void**>(&g_shownLoc[k]), nullptr);
        g_pair[k] = Pair{};   // the objects went with their level: never touched again
    }
    g_level = level;
}

// one quad of pair k on g_level: created / re-found, material = icon (bright or dim); false = not usable this tick
bool EnsureQuad(int k, int which, int icon, ULONGLONG now, int* why)
{
    Quad& q = g_pair[k].q[which];
    *why = kWhyFault;
    if (q.failed) { return false; }
    if (q.obj) {
        bool alive = false;
        if (!SafeAlive(g_level, q.obj, q.id, &alive) || !alive) { q.obj = nullptr; q.mat = -1; g_pair[k].shown = false; }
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
        // [PROBE: OBJMARK] gate=none  site=HEADSET  log-only=yes
        LOG("objmarks: [OBJMARK] %s (logged unconditionally, #%ld) - pair %d %s, level %p: CreateObject(ModelObject) %s -> object %p, id %d %s | "
            "flags 0x%X: %s",
            q.obj ? "QUAD CREATED" : "*** QUAD NOT CREATED - this pair's marker stays flat on this level ***", n, k, which ? "dim" : "bright",
            g_level, called ? "returned" : "FAULTED", obj, id, idOk ? "(FindObjectByID hands it back)" : "*** FindObjectByID does NOT hand it back ***",
            static_cast<unsigned>(flags), occ);
        if (!q.obj) { return false; }
    }
    if (q.mat != icon) {
        if (now - g_packMs < kPackSettleMs) { *why = kWhySettle; return false; }   // the pack's registration timing is not read (promptquad's 2 s)
        char mat[96] = {};
        std::snprintf(mat, sizeof(mat), "dlvr_obj_%s%s.mat", kIcons[icon], which ? "_dim" : "");
        bool ok = false;
        const bool called = SafeReplace(q.obj, mat, &ok);
        if (!called || !ok) {
            q.failed = true;
            const LONG n = ++g_nSwapFail;
            // [PROBE: OBJMARK] gate=none  site=HEADSET  log-only=yes
            LOG("objmarks: [OBJMARK] *** SWAP FAILED (#%ld) - ReplaceMaterial(\"*\" -> \"%s\") on pair %d's object %p %s: this pair's marker "
                "stays flat on this level ***", n, mat, k, q.obj, !called ? "FAULTED" : "returned FALSE");
            return false;
        }
        q.mat = icon;
    }
    return true;
}

void NoteNoIcon(const char* name)
{
    for (int i = 0; i < g_noIconN; ++i) { if (std::strcmp(g_noIconBuf[i], name) == 0) { return; } }
    if (g_noIconN >= 32) { return; }
    std::snprintf(g_noIconBuf[g_noIconN], sizeof(g_noIconBuf[0]), "%s", name);
    ++g_noIconN;
    // [PROBE: OBJMARK] gate=none  site=HEADSET  log-only=yes
    LOG("objmarks: [OBJMARK] NO ICON (once per name) - the game's icon \"%s\" has no image in dlvr_objmarks_PC.rpack: its marker stays "
        "on the flat HUD", name[0] ? name : "(no row icon - the game's default)");
}

}  // namespace

void ObjMarksTick()
{
    if (!TickReady()) { return; }
    const ULONGLONG now = GetTickCount64();
    // the level - published for the location hook's seen-set, and the parent of our quads
    void* level = nullptr;
    const uintptr_t pl = cheatgame::LocalPlayer();
    if (pl && !SafeGetLevel(pl, &level)) { level = nullptr; }
    InterlockedExchangePointer(const_cast<void**>(&g_levelPub), level);
    // the new-objective hold: a new stamp re-arms 11 s; they count down only while a marker of ours was shown (the previous tick)
    const LONG64 stamp = g_newObjMs;
    if (stamp && stamp != g_holdStamp) { g_holdStamp = stamp; g_hold.Arrive(); }
    const double stepS = g_holdLastMs && now >= g_holdLastMs ? static_cast<double>(now - g_holdLastMs) / 1000.0 : 0.0;
    g_holdLastMs = now;
    const long endedBefore = g_hold.Ended(), gaveUpBefore = g_hold.GaveUp();
    const double holdS = g_hold.Step(stepS, g_shownAnyPrev);
    if ((g_hold.Ended() != endedBefore || g_hold.GaveUp() != gaveUpBefore) && ++g_holdLogs <= 40) {
        const double firstS = g_hold.FirstShownAge();
        // [PROBE: OBJMARK] gate=none  site=HEADSET  log-only=yes
        LOG("objmarks: [OBJMARK] NEW OBJECTIVE HOLD ENDED (first 40) - %s %.1f s after it arrived; first shown %.1f s after it arrived "
            "(-1 = never) | holds ended by showing %ld, given up %ld", g_hold.GaveUp() != gaveUpBefore ? "GIVEN UP (2 min)"
            : "shown its 11 s,", g_hold.Age(), firstS, g_hold.Ended(), g_hold.GaveUp());
    }
    // the component's timer: held, never lowered
    uintptr_t comp = 0;
    if (!SafeComp(&comp)) { comp = 0; }
    bool compVisible = false;
    if (comp) {
        float timer = 0.0f;
        if (cheatgame::ReadF32(comp + kTimerOff, timer)) {
            const double nowS = static_cast<double>(now) / 1000.0;
            const float w = objmarks::HoldTimer(timer, nowS, holdS > 0.0 ? nowS + holdS : 0.0, ObjMarkAlways);
            if (std::isfinite(w) && cheatgame::WriteF32(comp + kTimerOff, w)) {
                ++g_nTimerWrites;
                const int cause = ObjMarkAlways && w <= 1.0f + 1e-6f ? 1 : 0;
                if (++g_timerFirst[cause] == 1) {
                    // [PROBE: OBJMARK] gate=none  site=HEADSET  log-only=yes
                    LOG("objmarks: [OBJMARK] TIMER START (first per cause, logged unconditionally) - cause %s: wrote %.2f s over the game's %.2f "
                        "(component %p)", cause ? "ui_objmark_always" : "a new objective", w, timer, reinterpret_cast<void*>(comp));
                }
            }
        }
        bool v = false;
        compVisible = SafeIsVisible(comp, &v) && v;
    }
    // the published elements
    ElemRec rec[kRecs] = {};
    const LONG s1 = g_wSeq;
    if (s1 & 1) { return; }   // being written: next tick
    for (int i = 0; i < kRecs; ++i) { rec[i] = g_wRec[i]; }
    if (g_wSeq != s1) { return; }   // torn: next tick
    float vm[12] = {};
    unsigned age = 0;
    const bool haveHead = CamHookGetRenderedViewMatrix(vm, &age);
    const float head[3] = { vm[3], vm[7], vm[11] };
    float size = ObjMarkSizeDeg;
    if (!(size >= 0.5f)) { size = 0.5f; }
    if (size > 5.0f) { size = 5.0f; }
    if (level && level != g_level) { ForgetLevel(level); }
    bool used[kPairs] = {};
    int index = 0;
    for (int i = 0; i < kRecs; ++i) {
        const ElemRec& r = rec[i];
        if (!r.elem) { continue; }
        const double ageS = now >= r.ms ? static_cast<double>(now - r.ms) / 1000.0 : -1.0;
        if (ageS > 1.0) { continue; }   // long gone (an old upsert slot): not counted
        const int icon = r.iconOk ? IconIndex(r.icon) : -1;
        if (r.iconOk && icon < 0) { NoteNoIcon(r.icon); }
        if (!r.iconOk) { NoteNoIcon(""); }
        objmarks::Why w = objmarks::ShowDecision(r.got != 0, icon >= 0, ageS, compVisible, index, true);
        if (w != objmarks::Why::Show) { ++g_notShown[WhyOf(w)]; continue; }
        if (!haveHead || !level || level != g_level) { ++g_notShown[kWhyNoHead]; continue; }
        const int k = index;
        const float dx = r.pt[0] - head[0], dy = r.pt[1] - head[1], dz = r.pt[2] - head[2];
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float sizeM = throwmarks::QuadSizeM(dist, size);
        float m[12] = {};
        const bool facingOk = sizeM > 0.0f && throwmarks::FacingMatrix(r.pt, head, sizeM, m);
        w = objmarks::ShowDecision(true, true, ageS, true, k, facingOk);
        if (w != objmarks::Why::Show) { ++g_notShown[WhyOf(w)]; continue; }
        ++index;
        used[k] = true;
        Pair& p = g_pair[k];
        if (p.elem != r.elem || p.loc != r.loc) {
            InterlockedExchangePointer(const_cast<void**>(&g_shownElem[k]), nullptr);   // a different element: no hide until it shows
            InterlockedExchangePointer(const_cast<void**>(&g_shownLoc[k]), nullptr);
            p.elem = r.elem;
            p.loc = r.loc;
        }
        int whyNot = kWhyFault;
        if (!EnsureQuad(k, 0, icon, now, &whyNot) || !EnsureQuad(k, 1, icon, now, &whyNot)) {
            ++g_notShown[whyNot];
            HidePair(k, whyNot, true);   // here level == g_level (checked above)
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
        // placed AND shown: the place hook may hide this element's flat marker (location first, element last - the hook reads the element)
        InterlockedExchangePointer(const_cast<void**>(&g_shownLoc[k]), r.loc);
        InterlockedExchangePointer(const_cast<void**>(&g_shownElem[k]), r.elem);
    }
    const bool touch = level != nullptr && level == g_level;
    for (int k = 0; k < kPairs; ++k) { if (!used[k]) { HidePair(k, kWhyStale, touch); } }
    // the new-objective hold's input for the next tick: was a marker of ours shown at the end of this one
    g_shownAnyPrev = false;
    for (int k = 0; k < kPairs; ++k) { if (g_pair[k].shown) { g_shownAnyPrev = true; } }
    // the 5 s summary line cut for 1.2 (trace 20261213_2130); its counters are still kept by their writers
}

}  // namespace dlvr
