// weaponfx.cpp - A HELD WEAPON's ELEMENTAL EFFECTS FOLLOW THE WEAPON WE PLACE (BETA). No key: armed under item_place_rel, the setting
// under which we, not the game, place the weapon's `holder`. Trace docs/traces/20261211_1603_weapon_fx_follow.md; design
// docs/superpowers/specs/2026-12-11-weapon-effects-follow-design.md (§2a); facts ENGINE_ARCHITECTURE w2_A2 1.6a, re_analysis wfx1..wfx11.
//
// WHY (Jay, RUN LW2): the effects "Don't swap over to the left hand with the weapon ... they don't actually follow the weapon position
//   correctly in the right hand either". The game creates each effect in CreateElementalFx (gamedll +767590) with ONE call, FX manager
//   vt+328 (engine +1CF890) at +7678D1, linking it to the WEAPON OBJECT with element -1 = no element. That object sits on the game's
//   handholder (D-101); what is drawn is the `holder` we place. D-86 forbids writing the weapon object - nothing here does.
// WHAT: that one call goes to FxCreateHook. For a held weapon whose latch checks, it does what +1CF890 does with the engine's own
//   functions, but links the effect to `holder` (item BUFFER 1's descriptor, INV-178: the one we write and the ctx-2 draw reads) with
//   the local offset = inverse(holderWorld) x rootWorld, so the effect world each update = holder x offset (= the root in flat). Anything
//   else = the game's own call, counted by reason.
// COST: WeaponFxNote per hand per update ~12 guarded reads, one accessor call (the one [ITEMREL] already makes on the same element), one
//   3x3 inverse + one 3x4 multiply; no RTTI walk, no WatchExec. FxCreateHook runs only when the game creates an effect.
#include "weaponfx.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../common/log.h"
#include "boneblend.h"        // PatchGameBytes, ItemPlaceRel
#include "weaponfx_logic.h"

#define LOG(...) ::dlvr::LogTo("dlvr_ovr2xr.log", __VA_ARGS__)

#if __has_include("../common/buildrva.h")
#include "../common/buildrva.h"
#define DLVR_WFX_GD(rva) ::dlvr::buildrva::Gd(rva)
#define DLVR_WFX_ENG(rva) ::dlvr::buildrva::Eng(rva)
#else
#define DLVR_WFX_GD(rva) (rva)
#define DLVR_WFX_ENG(rva) (rva)
#endif

namespace dlvr {
namespace {

// Steam rvas (OUR gamedll 97046bba / engine e9fbfc2c); EGL through common/buildrva_table.h (tools/egl_allowlist.tsv, exact or refused).
constexpr uintptr_t kSiteRva     = 0x7678D1;   // CreateElementalFx's `call [r10+148h]` (wfx7_createfx_asm_ours.txt:205)
constexpr uintptr_t kFxCreateRva = 0x1CF890;   // CFXManagerBind vt+328 FXCreateSequence (wfx5)
constexpr uintptr_t kMkSeqRva    = 0x1D5740;   // CFXRuntimeManager CreateSequence (rt, def) -> seq
constexpr uintptr_t kSetupRva    = 0x1D6AC0;   // (seq, pos, dir, obj, elem, mtx): obj 0 -> sets +160 / flag 0x80, links nothing
constexpr uintptr_t kLinkRva     = 0x1D26F0;   // (seq, obj, desc): the engine's own link
constexpr uintptr_t kRegRva      = 0x1D7490;   // (rt, seq, 0, 0) -> the handle +1CF890 returns

// +7678CC..+7678D7: `mov [rsp+20h], rsi` (ctrl) then the 7-byte call - the 12 bytes checked; the last 7 are replaced.
constexpr unsigned char kSiteCtx[12] = { 0x48, 0x89, 0x74, 0x24, 0x20, 0x41, 0xFF, 0x92, 0x48, 0x01, 0x00, 0x00 };
struct Pro { uintptr_t rva; unsigned char b[8]; const char* name; };
constexpr Pro kPro[5] = {
    { kFxCreateRva, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C }, "FXCreateSequence +1CF890" },
    { kMkSeqRva,    { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74 }, "CreateSequence +1D5740" },
    { kSetupRva,    { 0x40, 0x53, 0x48, 0x81, 0xEC, 0xB0, 0x00, 0x00 }, "sequence setup +1D6AC0" },
    { kLinkRva,     { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C }, "link +1D26F0" },
    { kRegRva,      { 0x40, 0x55, 0x57, 0x48, 0x83, 0xEC, 0x68, 0x48 }, "register +1D7490" },
};

typedef uint64_t (__fastcall* CreateFn)(void* mgr, void* def, void* pos, void* dir, void* ctrl, int elem);
typedef void* (__fastcall* MkSeqFn)(void* rt, void* def);
typedef char (__fastcall* SetupFn)(void* seq, const float* pos, const float* dir, void* obj, int elem, const float* mtx);
typedef void (__fastcall* LinkFn)(void* seq, void* obj, void* desc);
typedef uint64_t (__fastcall* RegFn)(void* rt, void* seq, uintptr_t a3, uintptr_t a4);
typedef const float* (__fastcall* GetWorldFn)(const void* model, int elem);

uintptr_t  g_fxCreate = 0;
MkSeqFn    g_mkSeq = nullptr;
SetupFn    g_setup = nullptr;
LinkFn     g_link = nullptr;
RegFn      g_reg = nullptr;
GetWorldFn g_getWorld = nullptr;
volatile LONG g_armed = 0;      // 1 once the site is patched
volatile LONG g_done = 0;       // 1 once installed or finally refused (not retried)

// ---- the per-hand latch, a seqlock: odd = being written ----
struct Latch {
    volatile LONG seq;
    volatile LONG busy;
    uintptr_t inner, holderDesc, rootDesc;
    int hid;
    ULONGLONG tick;
    float off[12];
};
Latch g_latch[2] = {};

// ---- counts (the 5 s line) ----
enum Why { kRelinked, kOtherMgr, kArgs, kNoLatch, kStale, kRootMismatch, kDescMismatch, kNoRuntime, kFault, kWhyN };
const char* const kWhyName[kWhyN] = { "relinked", "other manager", "args not (def, ctrl, no pos/dir, -1)", "no latch (not a held weapon)",
                                      "latch stale > 500 ms", "root desc != obj+232", "holder desc != buffer 1", "no FX runtime",
                                      "fault in an engine call" };
volatile LONG g_why[kWhyN] = {};
volatile LONG g_whyLogged[kWhyN] = {};
volatile LONG g_noteOk = 0, g_noteRootDirty = 0, g_noteBadRead = 0, g_noteSingular = 0;
volatile LONG g_deferred = 0, g_deferLogged = 0;

// DEFERRAL. UpdateElementalFxAndSound calls CreateElementalFx on EVERY update while the effect's handle is 0
// (re_analysis/wfx2_elemental_fx_ours.c:2684-2685), and +1CF890 itself returns 0 on its own failures - so a 0 return is a retry
// next update. A weapon just drawn can ask before HookCorrectItem has latched it; it is deferred up to kDeferMs per object, then
// left to the game. 8 objects, oldest replaced; a busy table = no deferral (never a wait).
constexpr ULONGLONG kDeferMs = 400;
struct Seen { uintptr_t obj; ULONGLONG first; };
Seen g_seen[8] = {};
LONG g_seenNext = 0;
volatile LONG g_seenLock = 0;

bool DeferOk(uintptr_t obj)
{
    if (InterlockedCompareExchange(&g_seenLock, 1, 0) != 0) { return false; }
    const ULONGLONG now = GetTickCount64();
    bool ok = false, found = false;
    for (Seen& s : g_seen) {
        if (s.obj == obj) { found = true; ok = now - s.first < kDeferMs; break; }
    }
    if (!found) {
        g_seen[g_seenNext] = Seen{ obj, now };
        g_seenNext = (g_seenNext + 1) % 8;
        ok = true;
    }
    InterlockedExchange(&g_seenLock, 0);
    return ok;
}

uintptr_t Rp(uintptr_t a)
{
    if (a < 0x10000) { return 0; }
    __try { return *reinterpret_cast<const uintptr_t*>(a); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool Rf12(uintptr_t a, float out[12])
{
    if (a < 0x10000) { return false; }
    __try { memcpy(out, reinterpret_cast<const void*>(a), 48); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool Rb(uintptr_t a, unsigned char* out)
{
    if (a < 0x10000) { return false; }
    __try { *out = *reinterpret_cast<const volatile unsigned char*>(a); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool Ru32(uintptr_t a, unsigned* out)
{
    if (a < 0x10000) { return false; }
    __try { *out = *reinterpret_cast<const volatile unsigned*>(a); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
const float* SafeGetWorld(uintptr_t model, int elem)
{
    if (!g_getWorld || !model) { return nullptr; }
    __try { return g_getWorld(reinterpret_cast<const void*>(model), elem); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

// Item BUFFER 1's descriptor array (inner+0x3A8 -> +0x20 -> +0x38; the walk +1D6AC0 does through dl_PickThreadBuffer, wfx5:261,
// and boneblend's DescArrayBaseForBuf(model, 1)).
uintptr_t DescArrayBuf1(uintptr_t inner)
{
    const uintptr_t p1 = Rp(inner + 0x3A8);
    const uintptr_t c = p1 ? Rp(p1 + 0x20) : 0;
    return c ? Rp(c + 0x38) : 0;
}

void LogWhyOnce(Why w, const char* detail)
{
    if (InterlockedCompareExchange(&g_whyLogged[w], 1, 0) == 0) {
        // [PROBE: WEAPONFX] gate=item_place_rel  site=HEADSET  log-only=yes
        LOG("boneblend: [WEAPONFX] first effect %s: %s - %s.", w == kRelinked ? "RELINKED" : "left to the game", kWhyName[w], detail);
    }
}

uint64_t __fastcall FxCreateHook(void* mgr, void* def, void* pos, void* dir, void* ctrl, int elem)
{
    const uintptr_t vt = Rp(reinterpret_cast<uintptr_t>(mgr));
    const CreateFn orig = reinterpret_cast<CreateFn>(vt ? Rp(vt + 0x148) : 0);
    if (!orig) { return 0; }   // the game's own call would fault on this manager; there is nothing to call
    Why w = kRelinked;
    Latch L = {};
    const uintptr_t obj = ctrl ? Rp(reinterpret_cast<uintptr_t>(ctrl) + 8) : 0;
    if (reinterpret_cast<uintptr_t>(orig) != g_fxCreate) { w = kOtherMgr; }
    else if (!def || !ctrl || pos || dir || elem != -1 || !obj) { w = kArgs; }
    else {
        bool found = false;
        for (int h = 0; h < 2 && !found; ++h) {
            for (int tries = 0; tries < 8; ++tries) {
                const LONG s1 = g_latch[h].seq;
                if (s1 & 1) { YieldProcessor(); continue; }
                MemoryBarrier();
                L.inner = g_latch[h].inner; L.holderDesc = g_latch[h].holderDesc; L.rootDesc = g_latch[h].rootDesc;
                L.hid = g_latch[h].hid; L.tick = g_latch[h].tick;
                memcpy(L.off, g_latch[h].off, sizeof(L.off));
                MemoryBarrier();
                if (g_latch[h].seq == s1) { found = L.inner == obj; break; }
            }
        }
        if (!found) { w = kNoLatch; }
        else if (GetTickCount64() - L.tick > 500) { w = kStale; }
        else if (Rp(obj + 232) != L.rootDesc) { w = kRootMismatch; }
        else {
            const uintptr_t arr = DescArrayBuf1(obj);
            if (!arr || arr + 48 * static_cast<uintptr_t>(L.hid) != L.holderDesc) { w = kDescMismatch; }
        }
    }
    void* rt = nullptr;
    if (w == kRelinked) {
        const uintptr_t m8 = Rp(reinterpret_cast<uintptr_t>(mgr) + 8);
        rt = m8 ? reinterpret_cast<void*>(Rp(m8 + 1992)) : nullptr;
        if (!rt) { w = kNoRuntime; }
    }
    if ((w == kNoLatch || w == kStale) && DeferOk(obj)) {
        InterlockedIncrement(&g_deferred);
        if (InterlockedCompareExchange(&g_deferLogged, 1, 0) == 0) {
            // [PROBE: WEAPONFX] gate=item_place_rel  site=HEADSET  log-only=yes
            LOG("boneblend: [WEAPONFX] first effect DEFERRED: obj %p has %s yet - returned 0 (no effect this update); the game asks "
                "again next update (wfx2:2684), for up to %llu ms, then it is left to the game.", reinterpret_cast<void*>(obj),
                w == kNoLatch ? "no latch" : "only a stale latch", static_cast<unsigned long long>(kDeferMs));
        }
        return 0;
    }
    if (w != kRelinked) {
        InterlockedIncrement(&g_why[w]);
        char d[96];
        _snprintf_s(d, sizeof(d), _TRUNCATE, "obj %p, elem %d", reinterpret_cast<void*>(obj), elem);
        LogWhyOnce(w, d);
        return orig(mgr, def, pos, dir, ctrl, elem);
    }
    // +1CF890's own sequence (wfx5:32-73), linked to `holder` with the offset as the effect's local.
    uint64_t handle = 0;
    bool fault = false;
    __try {
        void* seq = g_mkSeq(rt, def);
        if (seq) {
            static const float kZero[3] = { 0.0f, 0.0f, 0.0f };
            g_setup(seq, kZero, nullptr, nullptr, -1, L.off);
            g_link(seq, reinterpret_cast<void*>(obj), reinterpret_cast<void*>(L.holderDesc));
            handle = g_reg(rt, seq, 0, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fault = true;
        handle = 0;
    }
    if (fault) {
        InterlockedIncrement(&g_why[kFault]);
        LogWhyOnce(kFault, "an engine call faulted inside the relink; this effect is missing (handle 0), the game recreates it");
        return 0;
    }
    InterlockedIncrement(&g_why[kRelinked]);
    char d[160];
    _snprintf_s(d, sizeof(d), _TRUNCATE, "obj %p -> holder elem %d (desc %p), offset angle %.2f deg, handle 0x%llX",
                reinterpret_cast<void*>(obj), L.hid, reinterpret_cast<void*>(L.holderDesc), wfx::RotAngleDeg(L.off),
                static_cast<unsigned long long>(handle));
    LogWhyOnce(kRelinked, d);
    return handle;
}

// One page within rel32 reach of the gamedll (invkeep.cpp AllocNear's walk, copied).
unsigned char* AllocNear(uintptr_t base)
{
    SYSTEM_INFO si = {};
    GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000;
    for (uintptr_t d = 0x01000000; d < 0x60000000; d += 0x00100000) {
        const uintptr_t cand[2] = { (base + 0x01000000 + d) & ~(gran - 1), base > d ? ((base - d) & ~(gran - 1)) : 0 };
        for (uintptr_t c : cand) {
            if (!c) { continue; }
            void* p = VirtualAlloc(reinterpret_cast<void*>(c), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (p) { return static_cast<unsigned char*>(p); }
        }
    }
    return nullptr;
}

bool BytesAre(uintptr_t a, const unsigned char* b, size_t n)
{
    __try { return memcmp(reinterpret_cast<const void*>(a), b, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void Refuse(const char* why)
{
    InterlockedExchange(&g_done, 1);
    // [PROBE: WEAPONFX] gate=item_place_rel  site=FLAT  log-only=yes
    LOG("boneblend: [WEAPONFX] NOT INSTALLED - %s. A weapon's elemental effects stay linked to the weapon object (the game's own "
        "call, unchanged).", why);
}

}  // namespace

void WeaponFxInstall()
{
    if (g_done) { return; }
    if (!ItemPlaceRel) { Refuse("item_place_rel=0 (the game places the weapon itself, so its own link is right)"); return; }
    const HMODULE gdh = GetModuleHandleA("gamedll_x64_rwdi.dll");
    const HMODULE engh = GetModuleHandleA("engine_x64_rwdi.dll");
    if (!gdh || !engh) { return; }   // not mapped yet - the tick retries
    const uintptr_t gd = reinterpret_cast<uintptr_t>(gdh), eng = reinterpret_cast<uintptr_t>(engh);
    const uintptr_t site = gd + DLVR_WFX_GD(kSiteRva);
    if (!BytesAre(site - 5, kSiteCtx, sizeof(kSiteCtx))) {
        char why[160];
        _snprintf_s(why, sizeof(why), _TRUNCATE, "gamedll +%zX does not hold CreateElementalFx's `mov [rsp+20h], rsi; call [r10+148h]` "
                    "(not the Steam 97046bba bytes, and no exact EGL row)", static_cast<size_t>(site - gd));
        Refuse(why);
        return;
    }
    for (const Pro& p : kPro) {
        if (!BytesAre(eng + DLVR_WFX_ENG(p.rva), p.b, sizeof(p.b))) {
            char why[160];
            _snprintf_s(why, sizeof(why), _TRUNCATE, "engine %s does not hold its Steam e9fbfc2c prologue (at +%zX)", p.name,
                        static_cast<size_t>(DLVR_WFX_ENG(p.rva)));
            Refuse(why);
            return;
        }
    }
    g_getWorld = reinterpret_cast<GetWorldFn>(GetProcAddress(engh, "?GetElementWorldMatrix@IModelObject@@QEBAAEBVmtx34@@H@Z"));
    if (!g_getWorld) { Refuse("the engine export IModelObject::GetElementWorldMatrix is not found"); return; }
    g_fxCreate = eng + DLVR_WFX_ENG(kFxCreateRva);
    g_mkSeq = reinterpret_cast<MkSeqFn>(eng + DLVR_WFX_ENG(kMkSeqRva));
    g_setup = reinterpret_cast<SetupFn>(eng + DLVR_WFX_ENG(kSetupRva));
    g_link = reinterpret_cast<LinkFn>(eng + DLVR_WFX_ENG(kLinkRva));
    g_reg = reinterpret_cast<RegFn>(eng + DLVR_WFX_ENG(kRegRva));
    unsigned char* page = AllocNear(gd);
    if (!page) { Refuse("no free page within rel32 reach of the gamedll for the stub"); return; }
    page[0] = 0x48; page[1] = 0xB8;   // mov rax, imm64 ; jmp rax
    const uintptr_t t = reinterpret_cast<uintptr_t>(&FxCreateHook);
    memcpy(page + 2, &t, 8);
    page[10] = 0xFF; page[11] = 0xE0;
    FlushInstructionCache(GetCurrentProcess(), page, 16);
    const intptr_t rel = static_cast<intptr_t>(reinterpret_cast<uintptr_t>(page)) - static_cast<intptr_t>(site + 5);
    if (rel > INT32_MAX || rel < INT32_MIN) { Refuse("the stub page is out of rel32 reach"); return; }
    unsigned char repl[7] = { 0xE8, 0, 0, 0, 0, 0x66, 0x90 };   // call stub ; 2-byte nop (runs after the return)
    const int32_t r32 = static_cast<int32_t>(rel);
    memcpy(repl + 1, &r32, 4);
    int attempts = 0;
    // [LOADBEARING: weapon fx call site] CreateElementalFx's create-and-link call (gamedll +7678D1) -> FxCreateHook. Without it every
    //      elemental effect is linked to the weapon object and stays on the game's handholder (RUN LW2).
    if (!PatchGameBytes(site, kSiteCtx + 5, repl, 7, &attempts)) {
        char why[120];
        _snprintf_s(why, sizeof(why), _TRUNCATE, "the call-site write was refused after %d attempt(s)", attempts);
        Refuse(why);
        return;
    }
    InterlockedExchange(&g_armed, 1);
    InterlockedExchange(&g_done, 1);
#if __has_include("../common/buildrva.h")
    const char* const buildName = ::dlvr::buildrva::BuildName(::dlvr::buildrva::ModuleBuild(::dlvr::buildrva::kGamedll));
#else
    const char* const buildName = "STEAM";
#endif
    // [PROBE: WEAPONFX] gate=item_place_rel  site=FLAT  log-only=yes
    LOG("boneblend: [WEAPONFX] INSTALLED - gamedll +%zX (CreateElementalFx's one create-and-link call) -> relink to the placed `holder` "
        "with the root offset (stub %p, %d attempt(s), %s build). Effects created from now on follow the weapon we place; items with "
        "no \"Holder\" and effects created before this line keep the game's link.", static_cast<size_t>(site - gd),
        static_cast<void*>(page), attempts, buildName);
}

void WeaponFxNote(int hand, uintptr_t item, int holderId)
{
    if (!g_armed || hand < 0 || hand > 1 || !item || holderId < 0) { return; }
    Latch& L = g_latch[hand];
    if (InterlockedCompareExchange(&L.busy, 1, 0) != 0) { return; }   // one writer per hand; a concurrent call skips this update
    const uintptr_t inner = Rp(item + 8);
    const uintptr_t arr = inner ? DescArrayBuf1(inner) : 0;
    const uintptr_t hd = arr ? arr + 48 * static_cast<uintptr_t>(holderId) : 0;
    // THE ROOT the game's own link resolves: obj+232 (+1D26F0 stores a2[29], +1D2A30 resolves it; wfx6:17, :637). (holder's desc
    // parent, D-100, was logged beside it as information only - the LATCH line cut for 1.2, trace 20261213_2130.)
    const uintptr_t rd = (hd && inner) ? Rp(inner + 232) : 0;
    const uintptr_t rc = rd ? Rp(rd + 0x20) : 0;                // its container + slot ([ROOTTRK]'s raw walk, INV-199)
    unsigned sd = 0;
    const bool sdOk = rd && Ru32(rd + 0x28, &sd);
    const unsigned slot = sd & 0xFFFu;
    const uintptr_t wArr = rc ? Rp(rc + 0x30) : 0;
    const uintptr_t fArr = rc ? Rp(rc + 0x40) : 0;
    unsigned char fl = 0;
    const bool flOk = fArr && Rb(fArr + slot, &fl);
    float rootW[12] = {}, holdW[12] = {}, off[12] = {};
    // A CARRIED root (the left wield's carry onto l_handholder, trace 20261213_1400; RUN LR10 latched 133-176 deg / 0.29-0.96 m carried vs
    // 10 deg / 0 m uncarried): the holder side is the body element the root rides, so the offset is the root's own local on its parent -
    // what the uncarried pair gives (the engine's holder sits on the handholder the root rides). COST: one pointer compare; carried = the
    // same accessor call on the body instead of the item.
    uintptr_t rideBody = 0;
    int rideElem = -1;
    const bool carried = LeftCarryRide(item, &rideBody, &rideElem);
    const float* hw = (hd && sdOk && wArr && flOk) ? (carried ? SafeGetWorld(rideBody, rideElem) : SafeGetWorld(item, holderId)) : nullptr;
    const bool rootOk = hw && !(fl & 2) && Rf12(wArr + 48 * static_cast<uintptr_t>(slot), rootW);
    const bool holdOk = rootOk && Rf12(reinterpret_cast<uintptr_t>(hw), holdW);
    float ang = -1.0f, tl = -1.0f;
    const bool offOk = holdOk && wfx::OffsetFromPair(holdW, rootW, off, &ang, &tl);
    if (!hw || !holdOk) {
        if (hw && flOk && (fl & 2)) { InterlockedIncrement(&g_noteRootDirty); }
        else { InterlockedIncrement(&g_noteBadRead); }
    } else if (!offOk) {
        InterlockedIncrement(&g_noteSingular);
    }
    if (offOk) {
        InterlockedIncrement(&L.seq);   // odd: being written
        MemoryBarrier();
        L.inner = inner; L.holderDesc = hd; L.rootDesc = rd; L.hid = holderId; L.tick = GetTickCount64();
        memcpy(L.off, off, sizeof(off));
        MemoryBarrier();
        InterlockedIncrement(&L.seq);   // even: stable
        InterlockedIncrement(&g_noteOk);
        // (the per-item LATCH / CARRIED LATCH lines and the 5 s summary cut for 1.2, trace 20261213_2130; the counters stay)
    }
    InterlockedExchange(&L.busy, 0);
}

}  // namespace dlvr
