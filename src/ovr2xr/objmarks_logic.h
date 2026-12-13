// objmarks_logic.h - the pure decisions of the quest objective markers at depth (objmarks.cpp). Plan docs/superpowers/plans/
// 2026-12-10-quest-objective-markers-at-depth.md Task 1; trace docs/traces/20261210_1600_objective_markers_at_depth.md. No Windows /
// game includes; tested by tests/objmarks_logic_test.cpp. The quad size and facing are throwmarks_logic.h's (QuadSizeM / FacingMatrix).
#pragma once

#include <cmath>
#include <cstddef>

namespace dlvr {
namespace objmarks {

// THE TIMER HOLD. Hud3dObjective shows its normal elements while its timer (+88) is > 0 and decrements it each update (OUR gamedll
// +501AD0); Survivor Sense writes 11.0 (+CECFB0). We hold it at >= the time left of a new objective's 11 s window (holdUntilS - nowS)
// and at >= 1.0 while the menu switch is on. Never lowers the game's own value; writes only when it would raise it by > 0.05 (the
// game decrements between our ticks - no write storm). NAN = do not write.
inline float HoldTimer(float gameTimer, double nowS, double holdUntilS, bool always)
{
    if (!std::isfinite(gameTimer) || !std::isfinite(nowS)) { return NAN; }
    double want = always ? 1.0 : 0.0;
    if (std::isfinite(holdUntilS) && holdUntilS - nowS > want) { want = holdUntilS - nowS; }
    if (!(want > 0.0) || !(want > static_cast<double>(gameTimer) + 0.05)) { return NAN; }
    return static_cast<float>(want);
}

// THE NEW-OBJECTIVE HOLD (trace docs/traces/20261210_1600_objmarks_newobj_hold.md; Jay "Fix it" after RUN OM1, where an objective given
// while the HUD was hidden - 15:28:03 - ran out its wall-clock 11 s unseen). On arrival kShowS are pending; they count down ONLY on steps
// where a marker of ours was shown (each step counts at most kMaxStepS, so a stall / load is not shown time); while pending, Step returns
// them (the caller holds the game's timer at >= that). The hold ends when they run out (Ended) or kGiveUpS after the arrival whatever
// happened (GaveUp). A new arrival re-arms. Game thread only (the caller's tick).
class NewObjHold {
public:
    static constexpr double kShowS = 11.0;      // as long as Survivor Sense shows it
    static constexpr double kGiveUpS = 120.0;   // Jay's write-up: give up 2 min after the arrival
    static constexpr double kMaxStepS = 0.1;
    void Arrive() { left_ = kShowS; age_ = 0.0; firstShownAge_ = -1.0; }
    double Step(double dtS, bool shownNow)
    {
        if (!(left_ > 0.0)) { return 0.0; }
        if (!std::isfinite(dtS) || !(dtS >= 0.0)) { dtS = 0.0; }
        age_ += dtS;
        if (shownNow) {
            if (firstShownAge_ < 0.0) { firstShownAge_ = age_; }
            left_ -= dtS < kMaxStepS ? dtS : kMaxStepS;
            if (!(left_ > 1e-9)) { left_ = 0.0; ++ended_; return 0.0; }
        }
        if (age_ >= kGiveUpS) { left_ = 0.0; ++gaveUp_; return 0.0; }
        return left_;
    }
    double Age() const { return age_; }
    double FirstShownAge() const { return firstShownAge_; }   // < 0 = not shown since the arrival
    long Ended() const { return ended_; }
    long GaveUp() const { return gaveUp_; }
private:
    double left_ = 0.0;
    double age_ = 0.0;
    double firstShownAge_ = -1.0;
    long ended_ = 0;
    long gaveUp_ = 0;
};

// "OBJECTIVE CHANGE" = the first time a normal (not forced) location registers with Hud3dObjective since its level appeared. A level
// change clears the set (a load re-registers every objective - the first registration of each is then a new-objective trigger, as on
// any level entry). Full (256) -> false: no trigger, counted in Overflow(). Not thread-safe: the caller locks.
class SeenSet {
public:
    static constexpr size_t kMax = 256;
    bool FirstTime(const void* loc, const void* level)
    {
        if (!loc) { return false; }
        if (level != level_) { Clear(); level_ = level; }
        for (size_t i = 0; i < n_; ++i) { if (locs_[i] == loc) { return false; } }
        if (n_ >= kMax) { ++overflow_; return false; }
        locs_[n_++] = loc;
        return true;
    }
    void Clear() { n_ = 0; }
    size_t Size() const { return n_; }
    long Overflow() const { return overflow_; }
private:
    const void* locs_[kMax] = {};
    size_t n_ = 0;
    const void* level_ = nullptr;
    long overflow_ = 0;
};

// WHY A PUBLISHED ELEMENT IS (NOT) SHOWN, checked in this order. recordAgeS = seconds since the HUD hook last published it (> 0.25 or
// < 0 or NaN = stale: the game stopped placing it - its timer ran out, a menu, a load); compVisible = the component's own visibility
// (the game hides Hud3dObjective - we follow); index = its place among this tick's shown markers (max 8); facingOk = FacingMatrix built.
enum class Why { Show, NoIcon, Stale, CompHidden, NoPoint, OverMax, Degenerate };
constexpr int kMaxMarkers = 8;

inline Why ShowDecision(bool havePoint, bool haveIcon, double recordAgeS, bool compVisible, int index, bool facingOk)
{
    if (!(recordAgeS >= 0.0 && recordAgeS <= 0.25)) { return Why::Stale; }
    if (!compVisible) { return Why::CompHidden; }
    if (!havePoint) { return Why::NoPoint; }
    if (!haveIcon) { return Why::NoIcon; }
    if (index < 0 || index >= kMaxMarkers) { return Why::OverMax; }
    if (!facingOk) { return Why::Degenerate; }
    return Why::Show;
}

// THE CHASE TRAPS AND SAFEHOUSES (trace 20261210_1850). Their LocationDefs (OUR locationsconfig.scr PursuitBreaker* / SafeDestination*)
// register in the component's normal list as a chase brings them in range; they are not objectives, so they must not start the
// new-objective hold (Jay: "Just do it as the game does" - shown when the game shows them: Survivor Sense). Exact, case-sensitive compare
// of the table's icon name; null / anything else -> false.
inline bool IsChaseIcon(const char* name)
{
    if (!name) { return false; }
    static const char* const kChase[] = { "map_breaker_activated", "map_breaker_deactivated", "map_breaker_enabled",
                                          "map_breaker_disabled", "map_breaker_ready", "map_safe_zone", "map_safe_zone_inactive",
                                          "map_safe_zone_unpowered" };
    for (const char* c : kChase) {
        const char* a = name;
        const char* b = c;
        while (*a && *a == *b) { ++a; ++b; }
        if (*a == 0 && *b == 0) { return true; }
    }
    return false;
}

}  // namespace objmarks
}  // namespace dlvr
