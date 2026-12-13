// weaponhold.h - the hold after a throw (trace docs/traces/20261211_1250_grip_speed_and_throw_hold.md): after a thrown (non-rope)
// melee weapon the hands stay empty until a catch, a manual swap or a load. A detour on the game's quick-slot select +BD6F60
// refuses the automatic draws (weaponhold_logic.h decides, unit-tested). Rides weapon_throw_grip - no key of its own.
#pragma once

namespace dlvr {

// meleethrow.cpp, at a throw the game accepted whose queued hit is not the rope throw (19), while weapon_throw_grip is on.
// COST: one SRW lock + a few writes, once per throw.
void WeaponHoldArm();

// meleethrow.cpp ThrowTick (camhook's 1 Hz worker): installs the detour while weapon_throw_grip is on (at most one try a second,
// capped), says an arm that lapsed, clears the hold when the switch goes off. COST: one SRW lock + GetTickCount64 per call.
void WeaponHoldTick();

// lidhand.cpp: the select's entry is our jmp (its own byte check then accepts it; its calls go through the hold as OTHER).
bool WeaponHoldLive();

// Fix list F2 / F3a (trace docs/traces/20261211_1420_throw_catch_build1.md): a non-rope throw was accepted and the game has not removed
// the thrown weapon yet (it still counts as "in hand"). meleethrow ThrowFrame (a press then is never a throw) and lidhand TryPromote (a
// caught weapon is not taken before that removal). COST: one shared SRW lock.
bool WeaponHoldArmed();

}  // namespace dlvr
