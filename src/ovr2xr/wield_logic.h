// The left-hand wield's per-update decision, pure (trace docs/traces/20261211_2000_f5b1_wield_end_grapple_yank.md). WieldLeftUpdate
// (weaponcatch.cpp) runs it once per ItemCtlPlace update of hand 0. Test: src_beta/src/tests/wield_logic_test.cpp.
#pragma once

namespace dlvr {
namespace wield {

constexpr int kHookType = 47;   // ItemType 47 = Hook, the grapple (INV-577; throwable.cpp kTypeHook; INVARIANTS R3 "meat_hook_a 47 (Hook)")

enum class Act {
    Clear,      // nothing armed
    End,        // a different item in hand 0: the left wield is over
    HeldOver,   // the grapple's hook in hand 0 while a wield is armed (gun or melee, trace 20261211_2015): the wield is kept, the weapon
                // returns left when the game draws it again
    Set,        // the armed item (left), or an empty hand / the fists (not left this update, the wield kept)
};

struct Out {
    Act  act;
    bool now;   // hand 0's item is the left-wielded weapon this update
};

// armed = the armed InventoryItem (0 none); inv = hand 0's InventoryItem (0 = empty); fists = hand 0 holds the fists; row = the melee grip
// row (-1 none); gun = the armed wield needs no row - a gun, or (trace 20261213_1904) a throwable whose placement is known; hand0Type =
// hand 0's ItemType when it is a different item (-1 = not read).
inline Out Decide(unsigned long long armed, unsigned long long inv, bool fists, int row, bool gun, int hand0Type)
{
    if (!armed) { return { Act::Clear, false }; }
    // the grapple's hook holds ANY armed wield over (trace 20261211_2015, Jay: "Fix the melee left wield for the grapple"); `gun` decides
    // only whether a melee item needs its row below
    if (inv && !fists && inv != armed) { return { (hand0Type == kHookType) ? Act::HeldOver : Act::End, false }; }
    return { Act::Set, inv != 0 && inv == armed && (row >= 0 || gun) };
}

// ---- LEFT-HANDED MODE (dominant_hand = Left; trace docs/traces/20261213_1840_dominant_hand.md; Jay 2026-12-13: "Dominant Hand",
// holsters "mirrored from the start"). weaponcatch.cpp DominantHandStep / DominantHandAfter / DominantFlipWanted run these.
constexpr unsigned long long kFirearmMask = 0x2501FC0000ULL;   // = lidhand.cpp kFirearmMask: types 18-24, 32, 34, 37 (the game's own test)
constexpr int kCrossbowType = 37;                               // = lidhand.cpp kCrossbowType (stays right: Jay, bows "require alot of work")
constexpr int kBowType = 35;                                    // INV-720: the bow is held in held slot 1
inline bool IsFirearm(int t) { return t >= 0 && t < 64 && ((kFirearmMask >> t) & 1ULL) != 0; }
// a weapon the left wield can carry - the left catch's own test (lidhand.cpp PromoteTake): a one-handed melee (12 Knife / 13 Stick,
// INV-644) or a firearm but the crossbow
inline bool LeftCapableGun(int t) { return IsFirearm(t) && t != kCrossbowType; }
// fix round 2 (trace 20261213_1904; Jay: throwables "still appear in the right hand, leading to a disparity attempting to throw them"): the
// game's own throwable test (throwable.cpp IsThrowableType = +BDD9B0's mask: 14, 25-31, 40-47, 117, 118, 120, 123) minus the grapple's
// hook 47 (it keeps its own LT and holds an armed wield over)
inline bool IsThrowable(int t)
{
    const unsigned u = static_cast<unsigned>(t);
    if (u <= 0x2Fu && ((0xFF00FE004000ull >> u) & 1ull) != 0) { return true; }
    const unsigned v = u - 117u;
    return v <= 6u && ((75u >> v) & 1u) != 0;
}
inline bool LeftThrowable(int t) { return IsThrowable(t) && t != kHookType; }
inline bool LeftCapable(int t) { return t == 12 || t == 13 || LeftCapableGun(t) || LeftThrowable(t); }
// Left mode: arm the wield for hand 0's item now? (inv = hand 0's InventoryItem, 0 = empty; armed = the armed one; heldStayRight = it is
// the weapon a RIGHT catch put in hand 0 - it stays right until another item is drawn, fix round 2)
inline bool DominantArms(bool left, unsigned long long inv, bool fists, unsigned long long armed, int type0, bool heldStayRight)
{
    return left && inv != 0 && !fists && inv != armed && !heldStayRight && LeftCapable(type0);
}
// hand 0 holds a WEAPON drawn in the RIGHT hand: a two-handed melee (15-17, INV-644), the crossbow, the bow, the weapon a right catch put
// there (heldStayRight), or a melee / gun the wield could carry but did not place left this update (a melee with no grip row). A throwable
// is never one (it is drawn for one throw; the triggers and holsters stay as Left mode had them). Anything else (the grapple's hook, a
// medkit, an unread type) is not one.
inline bool RightOnly0(unsigned long long inv, bool fists, bool placedLeft, int type0, bool heldStayRight)
{
    if (!inv || fists || placedLeft) { return false; }
    if (heldStayRight) { return true; }
    return (type0 >= 15 && type0 <= 17) || type0 == kCrossbowType || type0 == kBowType ||
           (LeftCapable(type0) && !LeftThrowable(type0));
}
// the holster sides in Left mode: mirrored from the start (empty hands and the fists too), normal while a weapon stays right
inline bool DominantFlip(bool left, bool rightOnly0, int type1) { return left && !rightOnly0 && type1 != kBowType; }

}  // namespace wield
}  // namespace dlvr
