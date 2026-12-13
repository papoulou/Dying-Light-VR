// Standalone unit test for src_beta/src/ovr2xr/wield_logic.h - NOT part of the DLL build (trace
// docs/traces/20261211_2000_f5b1_wield_end_grapple_yank.md). RUN F5B1 19:05:49: the grapple's Hook (ItemType 47) in hand 0 ENDED a left gun
// wield, and the gun came back in the right hand. The hook of a left GUN wield holds the wield over; everything else is the old rule.
// Exit = failures.
#include "wield_logic.h"

#include <cstdio>

using namespace dlvr::wield;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

constexpr unsigned long long kGun = 0x1E1BE856CE0ULL, kHook = 0x1E1CF01B700ULL, kOther = 0x1E1A1710320ULL;

int main()
{
    // nothing armed -> Clear, never left
    {
        const Out o = Decide(0, kGun, false, -1, true, 18);
        CHECK(o.act == Act::Clear && !o.now);
    }
    // the armed gun in hand 0 -> left (a gun needs no row)
    {
        const Out o = Decide(kGun, kGun, false, -1, true, 18);
        CHECK(o.act == Act::Set && o.now);
    }
    // THE FIX: the grapple's Hook (47) in hand 0 while a GUN is armed -> held over, not ended, not left this update
    {
        const Out o = Decide(kGun, kHook, false, -1, true, kHookType);
        CHECK(o.act == Act::HeldOver);
        CHECK(!o.now);
    }
    // ... and the gun back afterwards -> left again
    {
        const Out o = Decide(kGun, kGun, false, -1, true, 18);
        CHECK(o.act == Act::Set && o.now);
    }
    // NEGATIVE: another item (not the hook) while a gun is armed -> ended (a switch, a right catch's draw)
    {
        const Out o = Decide(kGun, kOther, false, -1, true, 21);
        CHECK(o.act == Act::End && !o.now);
    }
    // NEGATIVE: the type did not read (-1) -> ended, as before
    {
        const Out o = Decide(kGun, kHook, false, -1, true, -1);
        CHECK(o.act == Act::End);
    }
    // THE MELEE FIX (trace 20261211_2015, Jay: "Fix the melee left wield for the grapple"): the hook (47) while a MELEE wield is armed
    // -> held over too, not left this update (the row the placement passes is -1 then: inv != armed)
    {
        const Out o = Decide(kGun, kHook, false, -1, false, kHookType);
        CHECK(o.act == Act::HeldOver);
        CHECK(!o.now);
    }
    // ... and the melee back afterwards with its kept row -> left again
    {
        const Out o = Decide(kGun, kGun, false, 3, false, 13);
        CHECK(o.act == Act::Set && o.now);
    }
    // ... but a melee back with no row (the grip map failed) -> not left, the wield kept (as before the hook)
    {
        const Out o = Decide(kGun, kGun, false, -1, false, 13);
        CHECK(o.act == Act::Set && !o.now);
    }
    // NEGATIVE: another item (not the hook) while a MELEE wield is armed -> ended, as before
    {
        const Out o = Decide(kGun, kOther, false, -1, false, 13);
        CHECK(o.act == Act::End && !o.now);
    }
    // NEGATIVE: a melee wield with the type unread (-1) -> ended, as before
    {
        const Out o = Decide(kGun, kHook, false, -1, false, -1);
        CHECK(o.act == Act::End);
    }
    // the fists in hand 0 -> not an end, not left
    {
        const Out o = Decide(kGun, kOther, true, -1, true, 10);
        CHECK(o.act == Act::Set && !o.now);
    }
    // an empty hand 0 -> not an end, not left (the wield kept)
    {
        const Out o = Decide(kGun, 0, false, -1, true, -1);
        CHECK(o.act == Act::Set && !o.now);
    }
    // a melee needs its row
    {
        CHECK(!Decide(kGun, kGun, false, -1, false, 12).now);
        CHECK(Decide(kGun, kGun, false, 4, false, 12).now);
    }

    // ---- LEFT-HANDED MODE (trace docs/traces/20261213_1840_dominant_hand.md) ----
    // the firearm mask = lidhand.cpp's comment: 18-24, 32, 34, 37 - and NOT the bow 35, nor 25 / 33 / 36 (misses on purpose)
    {
        const int in[] = { 18, 19, 20, 21, 22, 23, 24, 32, 34, 37 };
        for (int t : in) { CHECK(IsFirearm(t)); }
        const int out[] = { -1, 0, 10, 12, 13, 15, 17, 25, 33, 35, 36, 47, 63, 64 };
        for (int t : out) { CHECK(!IsFirearm(t)); }
    }
    // left-capable = 12 / 13 / a firearm but the crossbow; the bow, the crossbow, two-handed melee, the fists, the hook are not
    {
        CHECK(LeftCapable(12) && LeftCapable(13) && LeftCapable(18) && LeftCapable(21) && LeftCapable(34));
        CHECK(!LeftCapable(37) && !LeftCapable(35) && !LeftCapable(15) && !LeftCapable(16) && !LeftCapable(17));
        CHECK(!LeftCapable(10) && !LeftCapable(47) && !LeftCapable(-1));
        CHECK(LeftCapableGun(21) && !LeftCapableGun(12) && !LeftCapableGun(37));
    }
    // fix round 2 (trace 20261213_1904): the throwable test = throwable.cpp IsThrowableType's mask; the hook 47 is not a LEFT throwable
    {
        const int in[] = { 14, 25, 26, 27, 28, 29, 30, 31, 40, 41, 42, 43, 44, 45, 46, 117, 118, 120, 123 };
        for (int t : in) { CHECK(LeftThrowable(t)); CHECK(LeftCapable(t)); }
        CHECK(IsThrowable(47) && !LeftThrowable(47) && !LeftCapable(47));
        const int out[] = { -1, 0, 10, 12, 13, 15, 18, 21, 24, 32, 35, 37, 48, 116, 119, 121, 122, 124 };   // misses on purpose
        for (int t : out) { CHECK(!LeftThrowable(t)); }
    }
    // DominantArms: only in Left mode, a new non-fists capable item
    {
        CHECK(DominantArms(true, kOther, false, 0, 13, false));        // a knife drawn, nothing armed -> arm
        CHECK(DominantArms(true, kOther, false, kGun, 21, false));     // a rifle drawn while another wield is armed -> arm the new one
        CHECK(DominantArms(true, kOther, false, kGun, 40, false));     // a throwing axe drawn -> arm (fix round 2)
        CHECK(DominantArms(true, kOther, false, kGun, 28, false));     // a grenade-type throwable -> arm
        CHECK(!DominantArms(true, kOther, false, 0, 21, true));        // the weapon a RIGHT catch put in hand 0 -> NOT armed (fix round 2)
        CHECK(!DominantArms(false, kOther, false, 0, 13, false));      // Right mode -> never
        CHECK(!DominantArms(true, kGun, false, kGun, 21, false));      // already armed -> not again
        CHECK(!DominantArms(true, 0, false, 0, -1, false));            // empty hand
        CHECK(!DominantArms(true, kOther, true, 0, 10, false));        // the fists
        CHECK(!DominantArms(true, kOther, false, 0, 16, false));       // a two-handed melee stays right
        CHECK(!DominantArms(true, kOther, false, 0, 37, false));       // the crossbow stays right
        CHECK(!DominantArms(true, kHook, false, 0, kHookType, false)); // the grapple's hook
        CHECK(!DominantArms(true, kOther, false, 0, -1, false));       // the type did not read
    }
    // RightOnly0: a weapon drawn right (two-handed melee, the crossbow, the bow, a right catch's, or a melee / gun not placed left)
    {
        CHECK(RightOnly0(kOther, false, false, 15, false) && RightOnly0(kOther, false, false, 17, false));
        CHECK(RightOnly0(kOther, false, false, 37, false) && RightOnly0(kOther, false, false, 35, false));
        CHECK(RightOnly0(kOther, false, false, 12, false));            // a knife with no grip row: drawn right
        CHECK(RightOnly0(kOther, false, false, 21, true));             // a RIGHT catch's gun (fix round 2)
        CHECK(RightOnly0(kOther, false, false, 13, true));             // a RIGHT catch's melee
        CHECK(!RightOnly0(kOther, false, false, 40, false));           // a throwable not (yet) placed left: never right-only
        CHECK(!RightOnly0(kOther, false, false, 28, false));
        CHECK(!RightOnly0(kOther, false, true, 12, false));            // ... placed left: not
        CHECK(!RightOnly0(kGun, false, true, 21, false));              // a gun placed left
        CHECK(!RightOnly0(0, false, false, -1, false));                // empty hand
        CHECK(!RightOnly0(kOther, true, false, 10, false));            // the fists
        CHECK(!RightOnly0(kHook, false, false, kHookType, false));     // the hook (the wield held over)
        CHECK(!RightOnly0(kOther, false, false, 1, false));            // a non-weapon item type
        CHECK(!RightOnly0(kOther, false, false, -1, false));           // an unread type
    }
    // Decide with a throwable armed: left only once its placement is known (the caller passes gun = placeable)
    {
        CHECK(!Decide(kOther, kOther, false, -1, false, 40).now);      // placement not known yet -> not left, kept
        CHECK(Decide(kOther, kOther, false, -1, false, 40).act == Act::Set);
        CHECK(Decide(kOther, kOther, false, -1, true, 40).now);        // placeable -> left
    }
    // DominantFlip: Left mode mirrored from the start; normal while a weapon stays right or the bow is in hand 1; never in Right mode
    {
        CHECK(DominantFlip(true, false, -1));                   // empty hands
        CHECK(!DominantFlip(true, true, -1));                   // a right-only weapon in hand 0
        CHECK(!DominantFlip(true, false, kBowType));            // the bow in held slot 1
        CHECK(DominantFlip(true, false, 12));                   // something else in hand 1
        CHECK(!DominantFlip(false, false, -1));                 // Right mode
    }
    std::printf("wield_logic: %d failure(s)\n", g_fail);
    return g_fail;
}
