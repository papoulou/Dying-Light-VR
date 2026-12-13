// weaponfx.h - a held weapon's elemental effects (electricity, fire, poison ...) follow the weapon we place, in either hand.
// Trace docs/traces/20261211_1603_weapon_fx_follow.md; design docs/superpowers/specs/2026-12-11-weapon-effects-follow-design.md.
#pragma once

#include <cstdint>

namespace dlvr {

// The once-a-second install tick (camhook): patches gamedll +7678D1 once, when item_place_rel is on and every byte checks.
void WeaponFxInstall();

// itempos::HookCorrectItem, after the original and after itemrel::Capture, for an item with a real "Holder" element `holderId`:
// latches inverse(holderWorld) x rootWorld for this hand (the engine's pair, before our placement writes the holder).
void WeaponFxNote(int hand, uintptr_t item, int holderId);

}  // namespace dlvr
