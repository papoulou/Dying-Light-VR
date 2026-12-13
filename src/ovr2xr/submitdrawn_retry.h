// submit_drawn_image's answer to a runtime error (trace docs/traces/20261211_1745_sd_fault_reenter.md). Pure: no OpenXR, no Windows,
// no logging - src/tests/submitdrawn_retry_test.cpp compiles it alone. ovr2xr.cpp's submit block (render thread) owns the one State.
//
// Before: the first runtime error on the eye chain left the mode for the WHOLE session (until the user unticked and ticked
// submit_drawn_image) - a user's 1.1 log 2026-12-11: one refused xrWaitSwapchainImage (-37) in the main menu put five minutes of play
// on the old path (INV-429's two-frame-late image). Now: back on the old path for kCooldownSubmits submits, then the normal switch-on
// (nothing held - the session-start switch) tries again; the kMaxFaults-th error stays off as before, so a runtime that refuses every
// time costs at most kMaxFaults - 1 retries a session. The untick clears it (the user's own "try again").
#pragma once

namespace dlvr {
namespace sdretry {

constexpr long long kCooldownSubmits = 90;   // ~1 s at 90 Hz on the old path before the next try
constexpr int       kMaxFaults = 5;          // the 5th runtime error in a session stays on the old path (the behaviour before this)

struct State {
    int       faults = 0;              // runtime errors that left the mode this session (since the last untick)
    long long lastFaultSubmit = -1;    // the submit counter at the newest one
};

inline void OnFault(State& s, long long submit)
{
    ++s.faults;
    s.lastFaultSubmit = submit;
}

inline bool Latched(const State& s) { return s.faults >= kMaxFaults; }

// May the switch-on start the mode at this submit? Never faulted: yes. Else only below the cap and after the cooldown.
inline bool MayStart(const State& s, long long submit)
{
    if (s.faults == 0) { return true; }
    if (Latched(s)) { return false; }
    return submit - s.lastFaultSubmit >= kCooldownSubmits;
}

// Submits spent on the old path since the newest fault (for the re-entry line); -1 = never faulted.
inline long long SinceFault(const State& s, long long submit) { return s.faults == 0 ? -1 : submit - s.lastFaultSubmit; }

inline void Reset(State& s) { s = State{}; }

}  // namespace sdretry
}  // namespace dlvr
