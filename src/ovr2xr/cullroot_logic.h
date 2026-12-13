// cullroot_logic.h - the pure decision for a gun wielded LEFT: its object (the engine culls the drawn gun by this object's box, ENGINE_ARCHITECTURE
// 2026-12-12 note) rides l_handholder while held left, and goes back to r_handholder when the wield ends with the same item still held. Trace
// docs/traces/20261212_1540_f5b3_left_gun_cull_root.md. boneblend.cpp LeftGunCullTick performs it through handcarry.h. Unit test
// src_beta/src/tests/cullroot_logic_test.cpp.
#pragma once

#include <cmath>

#include "handcarry_logic.h"   // handcarry::ComposeLocal / InvertAffine - the carry's own maths (local = rel x found)

namespace dlvr {
namespace cullroot {

// The object's local on l_handholder = kBoxTurn x its local on r_handholder (handcarry rel). The left hold is the right one mirrored twice
// (wieldmirror Hold: inv(C) x P x F_0), which turns the drawn gun 180 deg about the barrel (Z) against a box carried over unturned.
// scratch/cull_box_survey.py over every gun mesh: REL = inv(Pl) x inv(C) x Pr x F_0 = this (det +1); unturned the gun sits up to 0.110 m out of
// its box (Ox 0.080 - it blinked in RUN LR2), turned 0.004 m for every gun. 3x4 row-major, no translation.
constexpr float kBoxTurn[12] = { -1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0 };

// THE EXACT BOX (trace 20261212_1730; RUN LR4 + scratch/lhh_box_survey.py: the box rides the ANIMATED l_handholder - 145-158 deg off its rest
// in the game's idle clips - so no constant turn holds; with kBoxTurn the Ox sat 95% outside its box). rel such that l_handholder x (rel x
// found) = the drawn holder with a UNIT basis: rel = inv(W35) x unit(Hd) x inv(found). W35 = l_handholder's world as the engine's accessor
// reads it, Hd = the holder world ItemCtlPlace wrote this update, found = the object's own local as it was found (handcarry homeLocal).
// False (rel untouched) when W35 / found is singular or Hd has a zero column.
inline bool ExactRel(const float W35[12], const float Hd[12], const float found[12], float rel[12])
{
    float iW[12], iF[12], Hn[12], t[12];
    if (!handcarry::InvertAffine(W35, iW) || !handcarry::InvertAffine(found, iF)) { return false; }
    for (int c = 0; c < 3; ++c) {
        const float l = std::sqrt(Hd[c] * Hd[c] + Hd[4 + c] * Hd[4 + c] + Hd[8 + c] * Hd[8 + c]);
        if (!(l > 1e-6f)) { return false; }
        for (int r = 0; r < 3; ++r) { Hn[4 * r + c] = Hd[4 * r + c] / l; }
    }
    for (int r = 0; r < 3; ++r) { Hn[4 * r + 3] = Hd[4 * r + 3]; }
    handcarry::ComposeLocal(iW, Hn, t);
    handcarry::ComposeLocal(t, iF, rel);
    return true;
}

enum class Act { None, Take, Retake, GiveBack, Forget };

struct In {
    bool want;       // a gun is wielded LEFT now (WeaponHandLeftGun) and an item is held
    bool active;     // our carry holds an object
    bool sameItem;   // the held item read this update is the carried object
    bool sameBody;   // the player body is the one the carry is on
    bool stillOn;    // the carried object still hangs on l_handholder (read back)
    bool namesOk;    // r_handholder / l_handholder checked by name on this body
    bool refused;    // a take was refused for this item already (not tried again until the item changes)
};

// In this order: a changed item or body is never called on again; the wield over -> home; wanted and not held -> take (once per item);
// held but moved off by the game -> attach again.
inline Act Decide(const In& in)
{
    if (in.active && (!in.sameItem || !in.sameBody)) { return Act::Forget; }
    if (!in.want) { return in.active ? Act::GiveBack : Act::None; }
    if (!in.active) { return (in.namesOk && !in.refused) ? Act::Take : Act::None; }
    if (!in.stillOn) { return Act::Retake; }
    return Act::None;
}

}  // namespace cullroot
}  // namespace dlvr
