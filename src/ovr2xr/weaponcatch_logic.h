// weaponcatch_logic.h - the catch decision for a thrown melee weapon (plan docs/superpowers/plans/2026-12-11-weapon-throw-catch.md
// Task 6; spec docs/superpowers/specs/2026-12-11-weapon-throw-catch-design.md §6.4). Pure logic, header-only, unit-tested by
// src_beta/src/tests/weaponcatch_logic_test.cpp. No game memory, no log: the caller (weaponcatch.cpp) reads the inputs once per pad
// poll and acts on the returned Step.
//
// Rules (Jay 2026-12-11):
//   - Catchable ONLY while in the air: the item's flying byte (+1376) clear -> Landed, forgotten (on the floor it is WH1's pickup).
//     A faulted byte read -> Lost. Still flying kMaxTrackMs after the throw -> Expired (a backstop; the lines carry the flight time).
//   - A catch = a grip press EDGE with the item within reachM, or a grip already held when the item is within reachM.
//   - No time window on the throwing (right) hand: any new edge catches. Its HELD-grip catch counts only after the item has been
//     outside the right hand's reach once (it leaves from that hand). The left hand has no such rule.
//   - A busy hand never catches. Both qualifying -> the nearer one. A rope throw / co-op -> said once, never a catch.
//   - One catch (or one forget) per tracked item: the caller must drop `tracked` before a new item is tracked.
#pragma once

#include <cmath>

namespace dlvr {
namespace wcatch {

constexpr double kMaxTrackMs = 3000.0;   // backstop only (Jay 2026-12-11: 10 s "way too long"); set from the run's logged flights
constexpr float  kGripPress = 0.5f;      // the grip hysteresis meleethrow_logic.h uses (mthrow::kGripPress / kGripRelease)
constexpr float  kGripRelease = 0.4f;

struct Params {
    float  reachM = 0.25f;              // LootReachM (WH1's reach)
    double maxTrackMs = kMaxTrackMs;
};

struct HandIn {
    bool  gripOk = false;
    float grip = 0.0f;
    bool  distOk = false;               // the hand and the item were both read this call
    float dist = 0.0f;                  // the hand's distance to the item (m) - WH1's measure (the hand to the item's box)
    bool  busy = false;                 // that hand carries / holds / owns its grip already
};

struct Input {
    double tMs = 0;
    bool   tracked = false;             // the caller holds a tracked item
    bool   rope = false;                // a Van Crane rope throw (type 19)
    bool   gone = false;                // the item no longer exists
    bool   flyingOk = false;            // the +1376 read did not fault
    bool   flying = false;              // the item's +1376 byte
    bool   solo = true;                 // not a co-op session
    double throwMs = 0;                 // when the item was tracked (the throw)
    HandIn hand[2];                     // [0] left, [1] right
};

enum class Ev { None, Tracked, Catch, Lost, Landed, Expired, RopeIgnored, CoopOff };

inline const char* EvName(Ev e)
{
    switch (e) {
    case Ev::None: return "None";
    case Ev::Tracked: return "TRACKED";
    case Ev::Catch: return "CATCH";
    case Ev::Lost: return "LOST";
    case Ev::Landed: return "LANDED";
    case Ev::Expired: return "EXPIRED";
    case Ev::RopeIgnored: return "ROPE - not offered";
    case Ev::CoopOff: return "CO-OP - catch off";
    }
    return "?";
}

struct Step {
    Ev     ev = Ev::None;
    int    side = -1;                   // 0 left / 1 right - valid for Catch
    float  dist = 0.0f;                 // the catching hand's distance to the item (m) - Catch
    double flightMs = 0.0;              // tMs - throwMs (Landed / Expired / Lost / Catch)
};

class Tracker {
public:
    Step Update(const Input& in, const Params& p)
    {
        // The grips run every call, tracked or not, so a press that began before the item was tracked is not an edge for it.
        bool edge[2] = { false, false };
        for (int h = 0; h < 2; ++h) {
            const bool was = down_[h];
            if (!in.hand[h].gripOk) {
                down_[h] = false;
            } else if (!down_[h] && in.hand[h].grip >= kGripPress) {
                down_[h] = true;
            } else if (down_[h] && in.hand[h].grip <= kGripRelease) {
                down_[h] = false;
            }
            edge[h] = down_[h] && !was;
        }

        Step st{};
        if (!in.tracked) {
            active_ = false;
            done_ = false;
            return st;
        }
        if (done_) { return st; }   // caught / forgotten: wait for the caller to drop it
        const bool first = !active_;
        if (first) {
            active_ = true;
            rightWasOut_ = false;
        }
        st.flightMs = in.tMs - in.throwMs;
        if (in.gone || !in.flyingOk) { return Finish(st, Ev::Lost); }
        if (in.rope) { return Finish(st, Ev::RopeIgnored); }
        if (!in.solo) { return Finish(st, Ev::CoopOff); }
        if (!in.flying) { return Finish(st, Ev::Landed); }
        if (st.flightMs > p.maxTrackMs) { return Finish(st, Ev::Expired); }

        int best = -1;
        float bestD = 0.0f;
        for (int h = 0; h < 2; ++h) {
            const HandIn& hi = in.hand[h];
            if (!hi.distOk || !std::isfinite(hi.dist)) { continue; }
            const float d = hi.dist;
            const bool inReach = d <= p.reachM;
            if (h == 1 && !inReach) { rightWasOut_ = true; }
            if (hi.busy || !inReach) { continue; }
            const bool held = down_[h] && (h == 0 || rightWasOut_);
            if (!edge[h] && !held) { continue; }
            if (best < 0 || d < bestD) {
                best = h;
                bestD = d;
            }
        }
        if (best >= 0) {
            st.side = best;
            st.dist = bestD;
            return Finish(st, Ev::Catch);
        }
        if (first) { st.ev = Ev::Tracked; }
        return st;
    }

    bool Active() const { return active_ && !done_; }

    // A new item replaces the tracked one (the caller's hand-off changed): forget the old one WITHOUT an Update, so the grip state - and
    // a press edge on the new item's first call - is kept.
    void Reset()
    {
        active_ = false;
        done_ = false;
        rightWasOut_ = false;
    }

private:
    Step Finish(Step st, Ev ev)
    {
        st.ev = ev;
        done_ = true;
        return st;
    }

    bool down_[2] = { false, false };
    bool active_ = false;
    bool done_ = false;
    bool rightWasOut_ = false;
};

}  // namespace wcatch
}  // namespace dlvr
