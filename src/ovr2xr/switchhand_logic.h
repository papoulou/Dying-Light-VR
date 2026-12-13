#pragma once
// switchhand_logic.h - the lever / safe-zone switch by hand's decisions, pure (no game types, no globals). Plan
// docs/superpowers/plans/2026-12-09-lever-and-safezone-switch-by-hand.md Task 4; spec docs/superpowers/specs/2026-12-09-lever-and-
// safezone-switch-by-hand-design.md (APPROVED 2026-12-09); trace docs/traces/20261209_1435_switch_hand.md. Tests:
// src/tests/switchhand_logic_test.cpp. The handle turns about ONE hinge as the game's clips turn it (Phase 1 Task 3: 0.00 mm travel,
// axis spread <= 0.03 deg): local = lidhand::LidLocal(offLocal, axis, deg) - the lids' maths, reused, not copied.
// Angles: deg = the handle's turn from its OFF pose about the row's axis (0 = OFF end, onDeg = ON end).
#include <cctype>
#include <cstring>

#include "lidhand_logic.h"         // LidLocal / LidAngleFromLocal / HandAngleDeg (the lids' hinge maths)
#include "switch_hinge_table.inc"  // dlvr::switchhand::SwitchHinge, kSwitchRows, kSwitchHinges - tools/switch_hinge_table.py (OUR data)

namespace dlvr::switchhand {

// ON / OFF = the switch state +824 (ENGINE_ARCHITECTURE "SWITCHES BY HAND - reads 2026-12-03"); TurnOn / TurnOff = actions 14 / 15.
constexpr int kStateOn = 3, kStateOff = 4, kActionTurnOn = 14, kActionTurnOff = 15;
constexpr float kReachM = 0.20f;        // the hand's grip point within this of the handle end takes it (spec call 1, the lids' size)
constexpr unsigned kForgetMs = 2000;    // a cached switch not gathered for this long and not held is forgotten (trace S5, my call)

// The action the game's press offers in a state (+A575B0: 4 -> 14 TurnOn, 3 -> 15 TurnOff), -1 for anything else.
inline int ActionFor(int state) { return state == kStateOff ? kActionTurnOn : state == kStateOn ? kActionTurnOff : -1; }

// The handle's angle at rest for a state: OFF -> 0, ON -> onDeg (anything else: 0).
inline float EndDeg(int state, float onDeg) { return state == kStateOn ? onDeg : 0.0f; }

// The game would offer this switch's press now (spec 4.3): ON / OFF, the action it offers is the one for that state (a DayTime panel
// out of hours offers 22; a refused player offers 0), and its own CanExecute(action) agrees. Only then do we take it over.
inline bool Publishable(int state, int action, bool canExecute)
{
    return canExecute && ActionFor(state) >= 0 && action == ActionFor(state);
}

// The game's pick becomes its own null pick ONLY when our part is ready on that switch AND it is publishable (spec 4.3 anti-goal).
inline bool PickIsNulled(bool ready, bool publishable) { return ready && publishable; }

// deg into the handle's travel [min(0, onDeg), max(0, onDeg)].
inline float ClampTravel(float deg, float onDeg)
{
    const float lo = onDeg < 0.0f ? onDeg : 0.0f, hi = onDeg < 0.0f ? 0.0f : onDeg;
    return deg < lo ? lo : (deg > hi ? hi : deg);
}

// One hand's hold on one switch. side -1 = nobody. startDeg = EndDeg(startState). flipped = the flip happened (or was refused) in
// this grab: the handle no longer follows the hand until it lets go and grabs again (spec call 3).
struct Grab {
    int   side = -1;
    int   startState = 0;
    float startDeg = 0.0f;
    float deg = 0.0f;
    bool  flipped = false;
};

// The handle crossed the flip point on its way to the OTHER end this tick: the point = startDeg + frac x (otherEnd - startDeg).
inline bool CrossesFlip(const Grab& g, float prevDeg, float nowDeg, float onDeg, float frac)
{
    if (g.flipped) { return false; }
    const float other = g.startDeg == 0.0f ? onDeg : 0.0f;
    const float p = g.startDeg + frac * (other - g.startDeg);
    return other > g.startDeg ? (prevDeg < p && nowDeg >= p) : (prevDeg > p && nowDeg <= p);
}

inline bool Follows(const Grab& g) { return g.side >= 0 && !g.flipped; }

// A hand may take a switch only when no hand holds it (a second hand on a held switch is refused).
inline bool CanTake(const Grab& owner, int side) { (void)side; return owner.side < 0; }

// After the game's execute: the state changed -> deg stays the angle the flip fired at (our writes stop; the game's stage jump draws
// the new state's end pose - ours is never written again in this grab); unchanged (the game refused) -> deg = startDeg (the caller
// writes the handle back there once). Either way no second flip in this grab.
inline Grab OnFlipResult(Grab g, int stateAfter)
{
    const bool changed = stateAfter != g.startState && (stateAfter == kStateOn || stateAfter == kStateOff);
    g.flipped = true;
    if (!changed) { g.deg = g.startDeg; }
    return g;
}

// Held, not flipped by us, and the state is no longer the one we grabbed in -> a partner / quest changed it: let go (spec 4.7).
inline bool StateChangedElsewhere(const Grab& g, int stateNow) { return g.side >= 0 && !g.flipped && stateNow != g.startState; }

// The palm pin (trace 20261209_1530, Jay SW1 "A"): the handle point the game tick published is pinned only while fresh - an older one
// (the tick stopped: a load, the feature idle), an unset one (0) or a clock behind the stamp is not.
constexpr unsigned kPinFreshMs = 100;
inline bool PinFresh(unsigned long long nowMs, unsigned long long atMs)
{
    return atMs != 0 && nowMs >= atMs && nowMs - atMs <= kPinFreshMs;
}

// THE FIST POINT (trace 20261209_1605; Jay's v2 placements 2026-12-09, backups/20261209_lever_palm_scene - read_back2 / fist_offset2,
// controls 0.6 mm / 10.0 mm): the point of the hand that goes ON the knob line, as an offset from the handholder in that hand's own
// <s>_hand frame (the frame boneblend's q lives in). [0] right, [1] left. Back toward the wrist ~10 mm on both hands.
constexpr float kFistOffset[2][3] = { { -0.010287f, 0.001675f, 0.001539f }, { -0.009500f, -0.001280f, 0.003853f } };
// Where on the knob line each hand's fist sits (bone frame x; the knob is centred on the bone's +x - table grip y / z < 0.6 mm).
constexpr float kLeverFistX[2] = { 0.206675f, 0.170219f };

// The handle point (bone frame) the fist point is pinned to: the lever = the knob line at that hand's spot; the safe-zone bar = its
// table grip (Jay posed only the lever). False for a bad row / side.
inline bool PinTarget(int row, int side, float out[3])
{
    if (row < 0 || row >= kSwitchRows || side < 0 || side > 1) { return false; }
    if (row == 0) { out[0] = kLeverFistX[side]; out[1] = 0.0f; out[2] = 0.0f; return true; }
    for (int k = 0; k < 3; ++k) { out[k] = kSwitchHinges[row].grip[k]; }
    return true;
}

// THE LEVER HOLD (trace 20261209_1625; Jay after SW3: "I can still rotate my hand around whilst grabbing it" -> "yes"): the whole hand
// (the <s>_hand bone's origin + rotation) in Jay's pose, in the lever's handle bone frame - drawn as the zipline grip is.
#include "switch_hold.inc"   // kLeverHold[2][12] - tools/switch_hand_poses.py (Jay's two v2 scenes; controls C1-C3 + a negative)

// The posed hold of `side` (0 right, 1 left) for a row: the lever only (the safe-zone bar has no posed hold - it keeps the fist pin).
// startState = the state the GRAB began in (fixed for the whole grab - trace 20261209_1700, Jay after RUN SW5): ON (3, the handle down)
// -> the PUSH-UP grip kLeverHoldUp; anything else -> the pull-down grip kLeverHold.
inline bool HoldFor(int row, int side, int startState, float out[12])
{
    if (row != 0 || side < 0 || side > 1) { return false; }
    const float* h = startState == kStateOn ? kLeverHoldUp[side] : kLeverHold[side];
    for (int k = 0; k < 12; ++k) { out[k] = h[k]; }
    return true;
}

// GetMeshName's string (folder, case, ".msh" vary) -> the table row whose mesh is EXACTLY its base name, else -1.
inline int MeshRow(const char* mesh)
{
    if (!mesh || !*mesh) { return -1; }
    const char* s = mesh;
    for (const char* q = mesh; *q; ++q) { if (*q == '/' || *q == '\\') { s = q + 1; } }
    char base[96] = {};
    size_t n = 0;
    for (; s[n] && n + 1 < sizeof(base); ++n) { base[n] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[n]))); }
    base[n] = 0;
    char* dot = std::strrchr(base, '.');
    if (dot) { *dot = 0; }
    for (int r = 0; r < kSwitchRows; ++r) { if (std::strcmp(base, kSwitchHinges[r].mesh) == 0) { return r; } }
    return -1;
}

// ---- THE TRAP BOX (spec docs/superpowers/specs/2026-12-09-trap-box-by-hand-design.md, APPROVED; plan
// docs/superpowers/plans/2026-12-09-trap-box-by-hand.md Task 3; trace docs/traces/20261209_2100_trap_box.md). PBreakerActivator
// electric_switch_box_a: the hatch (no game action) and the switch (the game's Use, action 3, arms the linked PursuitBreaker: its
// +449 byte 0 -> 1 - ENGINE_ARCHITECTURE "TRAP BOX BY HAND - plan Task 1 reads, 2026-12-09"). The box has NO state; success is read on
// the trap. Angles: the hatch from shut (0) to kTrapHatch.onDeg; the switch from 0 to kTrapSwitch.onDeg (one way).
}   // namespace dlvr::switchhand
#include "trap_box_table.inc"   // kTrapHatch / kTrapSwitch / kTrapBreakers / kTrapClearDeg / kTrapSwitchByTwist - tools/switch_hinge_table.py --trap
namespace dlvr::switchhand {

constexpr int kActionUse = 3;   // +9EF050 (PBreakerActivator slot 179) when info+8 == 0

// GetMeshName's string (folder, case, ".msh" vary) -> true only for EXACTLY the trap box mesh (the car alarm's bonnet and the bbox
// PBreakerActivators keep the game's press). MeshRow's base-name rule.
inline bool IsTrapMesh(const char* mesh)
{
    if (!mesh || !*mesh) { return false; }
    const char* s = mesh;
    for (const char* q = mesh; *q; ++q) { if (*q == '/' || *q == '\\') { s = q + 1; } }
    char base[96] = {};
    size_t n = 0;
    for (; s[n] && n + 1 < sizeof(base); ++n) { base[n] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[n]))); }
    base[n] = 0;
    char* dot = std::strrchr(base, '.');
    if (dot) { *dot = 0; }
    return std::strcmp(base, kTrapHatch.mesh) == 0;
}

// The game would take the box's press now (spec 4.2): it offers Use, its own CanExecute (+AD1310 -> +AD1480) agrees, and the linked
// trap was read (pointer, PursuitBreaker vtable, +449). Only then is the switch ours and the pick nulled.
inline bool TrapPublishable(int action, bool canExecute, bool trapOk) { return trapOk && canExecute && action == kActionUse; }

// The hand can reach the switch (spec 4.5): the hatch open at least clearDeg on the side its travel goes (clearDeg signed as onDeg).
inline bool SwitchReachable(float hatchDeg, float clearDeg, float hatchOnDeg)
{
    return hatchOnDeg >= 0.0f ? hatchDeg >= clearDeg : hatchDeg <= clearDeg;
}

// Which part a free hand takes (plan Task 3): the switch whenever it may be taken and is within kReachM; else the hatch within kReachM.
enum class Part { None, Hatch, Switch };
inline Part PickPart(float dHatch, float dSwitch, bool switchOk)
{
    if (switchOk && dSwitch <= kReachM) { return Part::Switch; }
    return dHatch <= kReachM ? Part::Hatch : Part::None;
}

// The hatch follows its hand only while no hand holds the switch (spec call: locked under a held switch - it cannot close through the
// hand).
inline bool HatchFollows(const Grab& hatch, const Grab& sw) { return hatch.side >= 0 && sw.side < 0; }

// The execute armed the trap: its +449 went 0 -> 1 across our call.
inline bool TrapArmedByUs(int armedBefore, int armedAfter) { return armedBefore == 0 && armedAfter == 1; }

// After the switch's execute: armed -> the switch stays at its end (written once by the caller); not armed (the game refused) -> back
// to 0. Either way no second flip in this grab.
inline Grab OnTrapFlipResult(Grab g, bool armed, float switchOnDeg)
{
    g.flipped = true;
    g.deg = armed ? switchOnDeg : 0.0f;
    return g;
}

// Held, not flipped by us, and the trap is armed now -> a partner / the game armed it: let go (spec 4.7).
inline bool TrapArmedElsewhere(const Grab& g, int armedNow) { return g.side >= 0 && !g.flipped && armedNow == 1; }

// REVIEW C1 (2026-12-09): HandAngleDeg is atan2 (+-180) and the hatch travels 177.84 deg, so ~2 deg past either stop the measured angle
// wraps and the clamp would snap the hatch to the OTHER end. The running angle is kept UNCLAMPED and continuous: raw is moved by whole
// turns to lie within 180 deg of the previous raw, then clamped by the caller.
inline float UnwrapNear(float raw, float prevRaw)
{
    while (raw - prevRaw > 180.0f) { raw -= 360.0f; }
    while (raw - prevRaw < -180.0f) { raw += 360.0f; }
    return raw;
}

// REVIEW I1 (2026-12-09): the switch is turned by the hand's TRAVEL applied at its grip as it was at the grab (anchor + hand - grab), so
// the measured radius is the arm's own (0.108 m) wherever inside the 0.20 m zone the hand took hold - a grab on the hub is steady.
inline void AnchoredHand(const float anchor[3], const float grab[3], const float hand[3], float out[3])
{
    for (int k = 0; k < 3; ++k) { out[k] = anchor[k] + (hand[k] - grab[k]); }
}

// The 4 breakers inside turn with the switch (spec call): the same fraction of their own travel, clamped.
inline float BreakerDeg(float switchDeg, float switchOnDeg, float breakerEndDeg)
{
    if (switchOnDeg == 0.0f) { return 0.0f; }
    float f = switchDeg / switchOnDeg;
    f = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
    return f * breakerEndDeg;
}

}   // namespace dlvr::switchhand
