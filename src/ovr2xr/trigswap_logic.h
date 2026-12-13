// F5b stage 1 (plan docs/superpowers/plans/2026-12-11-f5b-stage1-left-wield-guns.md Task 3, trace
// docs/traces/20261211_1820_f5b_pure_mirror_trigswap.md): the trigger SWAP latch, pure. While a gun is wielded in the LEFT hand the
// left trigger fires and the right trigger is the grapple (Jay D1 "Left Trigger" + the grapple follow-up "swapped intermittently").
// The mapping changes only while BOTH triggers are released, so a trigger held through the edge keeps its meaning (a held grapple
// trigger never becomes a shot, a held shot never becomes the hook).
#pragma once

namespace dlvr {
namespace trigswap {

struct Latch {
    bool swapped = false;
};

// One poll: `want` = a gun is wielded left now. Returns the mapping in force after this poll.
inline bool Step(Latch& s, bool want, float lt, float rt, float released)
{
    if (want != s.swapped && lt <= released && rt <= released) { s.swapped = want; }
    return s.swapped;
}

}  // namespace trigswap
}  // namespace dlvr
