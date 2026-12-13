// The holsters' sides while a gun is wielded in the LEFT hand (F5b stage 3 build 1, plan Task 3) - pure, no Windows, no OpenXR:
// src_beta/src/tests/holster_flip_test.cpp compiles it on its own. holster.cpp owns the latch and everything with side effects.
//
// The gun hand keeps the weapon switch and the item swap, the free hand keeps the ammo pouch, heal and torch. With the gun on the
// left the two hips swap what they do (each hip keeps its own hand, placed centre and radius); the shoulder, the chest and the
// temple are the same placements mirrored to the other side of the body.
#pragma once

#include "holster_logic.h"
#include "holster_place_logic.h"

namespace dlvr::holster::flip {

enum Job { kWeaponSwitch, kItemSwap, kPouch, kHeal, kTorch, kJobs };

struct Use {
    int  place;     // holster_place_logic.h's zone: whose centre / radius / body frame
    int  hand;      // 0 = right, 1 = left
    bool mirrorX;   // the centre mirrored to the other side
};

inline Use UseOf(Job j, bool flipped)
{
    switch (j) {
        case kWeaponSwitch: return { place::kShoulder, flipped ? 1 : 0, flipped };
        case kItemSwap:     return flipped ? Use{ place::kLHip, 1, false } : Use{ place::kRHip, 0, false };
        case kPouch:        return flipped ? Use{ place::kRHip, 0, false } : Use{ place::kLHip, 1, false };
        case kHeal:         return { place::kLChest, flipped ? 0 : 1, flipped };
        default:            return { place::kHead, flipped ? 0 : 1, flipped };   // kTorch
    }
}

inline Job JobAt(int placeZone, bool flipped)
{
    switch (placeZone) {
        case place::kShoulder: return kWeaponSwitch;
        case place::kRHip:     return flipped ? kPouch : kItemSwap;
        case place::kLHip:     return flipped ? kItemSwap : kPouch;
        case place::kLChest:   return kHeal;
        default:               return kTorch;
    }
}

inline Use UseOfPlace(int placeZone, bool flipped) { return UseOf(JobAt(placeZone, flipped), flipped); }

inline Vec3 CentreInUse(const Vec3& c, const Use& u) { return u.mirrorX ? Vec3{ -c.x, c.y, c.z } : c; }
inline Params InUse(const Params& p, const Use& u) { return u.mirrorX ? MirrorX(p) : p; }

// The side after this poll. busy = a holster press still squeezed, or a wheel open: it ends on the side it started. placing = a
// holster is being placed by hand: the normal layout, at once.
inline bool StepSide(bool now, bool want, bool busy, bool placing)
{
    if (placing) { return false; }
    return busy ? now : want;
}

}  // namespace dlvr::holster::flip
