#pragma once
// The per-weapon controller grip offset (Jay 2026-12-09: "Controller grip offsets - We need to make them individual to each weapon";
// testers: "the hand sits right on some weapons, off on others"). Trace docs/traces/20261209_1048_weapon_grip_offset.md; spec
// docs/superpowers/specs/2026-12-09-per-weapon-grip-offset-design.md. The pure part is weaponoffset_logic.h.
//
// Each weapon MODEL may carry six offsets (cm, grip frame, -10..10) that ADD to rig_hand_offset_* while that model is held: the live
// model is the right hand's, else the left hand's (fists / empty = none), and BOTH hands take its values. Stored in
// dlvr\weapon_offsets.txt (lazy-loaded at the first WeaponOffsetOnHeld call; saved on a slider release / Reset). No file = no record =
// every getter exactly as before this feature.
// 2026-12-09 (Jay: "It's more the rotation that's the issue" -> "Keep position and add rotation"): each record also carries six hand
// ANGLES (degrees, -90..90) that ADD to the hand-angle dials in the arm solve - WeaponOffsetAngleDeg.
// 2026-12-09 (Jay (c): "On the weapon only"; trace docs/traces/20261209_1235_weapon_minors_c_d.md): the record's LEFT values act only
// while the left hand is ON the weapon - it holds the live model itself (the bow), or grips the right's weapon two-handed
// (TwoHandGripping). A free left hand takes 0 from the record. The RIGHT values are unchanged.
#include <cstddef>
#include <cstdint>

namespace dlvr {

// Game thread, from CheckHeldItems (boneblend.cpp) on EVERY call: the two held models (0 = empty) and whether each is the fists.
// COST: one guarded <= 96-byte mesh read of the live hand's model + a key strip + a compare; the table lookup and the publish only
// on a live-model change. The first call loads the file and logs the [WEAPONOFFSET] FIRST line. Also publishes whether the LEFT
// values act (weaponoffset::LeftValuesApply with TwoHandGripping) - + one bool and one interlocked read, a log line on each change.
void WeaponOffsetOnHeld(uintptr_t rightModel, uintptr_t leftModel, bool rightFists, bool leftFists);

// Any thread (the locate, the wrist HUD submit): the live record's offset for one hand (side 0 = right, 1 = left) in the GRIP frame,
// metres - x = right, y = up, z = -forward (as RigHandOffsetLocalM). False (out = 0) when there is no live record or it is zero for
// that hand. COST: one seqlock read of 6 floats; no lock, no allocation.
bool WeaponOffsetLocalM(int side, float out[3]);

// The game thread (SolveArmIk, boneblend.cpp GripPitchDial / GripYawDial / GripRollDial): one per-weapon hand ANGLE of the live record,
// degrees, ADDED to the matching hand-angle dial (trace docs/traces/20261209_1125_weapon_grip_rotation.md). side 0 = right, 1 = left;
// which 0 = bend A (rig_grip_pitch_deg), 1 = bend B (yaw), 2 = twist (roll). 0 with no live record. COST: one seqlock read of 1 float.
float WeaponOffsetAngleDeg(int side, int which);

// Menu (render thread): the live model's key and its twelve values (cm: R fwd, R up, R right, L fwd, L up, L right; then degrees:
// R bend A, R bend B, R twist, L bend A, L bend B, L twist; 0 when it has no record). False = no live model (nothing held / fists /
// mesh not read yet / the file not loaded yet). 12 = weaponoffset::kValues (static_assert in weaponoffset.cpp).
bool WeaponOffsetLive(char* model, size_t n, float v[12]);

// When WeaponOffsetSet writes the file (Jay 2026-12-09 (c): "1 s after last step"): No = a drag frame (live only); Now = a slider
// release / Reset (at once; also writes any pending step); Soon = an arrow step (once, weaponoffset::kStepSaveDelayS after the LAST
// step - WeaponOffsetSaveIfDue).
enum class WeaponOffsetSave { No, Now, Soon };

// Menu: set a model's twelve values (clamped -10..10 cm / -90..90 deg, rounded to 0.1). Republishes when `model` is the live one.
void WeaponOffsetSet(const char* model, const float v[12], WeaponOffsetSave save);

// Menu: drop a model's record (all zero), republish if live, save at once.
void WeaponOffsetReset(const char* model);

// OverlayPoll, EVERY frame (menu open or shut; the same thread as the menu): writes the file once an arrow-step save is due.
// COST: one volatile read when nothing is pending.
void WeaponOffsetSaveIfDue();

}  // namespace dlvr
