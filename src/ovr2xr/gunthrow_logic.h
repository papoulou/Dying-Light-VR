// F5a - the FIREARM grip throw's decision (docs/superpowers/specs/2026-12-11-firearm-throw-catch-design.md §2 F5a; trace
// docs/traces/20261211_1656_gun_throw.md). Pure: no OpenXR, no Windows, no logging - src_beta/src/tests/gunthrow_logic_test.cpp
// compiles it alone. lidhand.cpp (GunThrowTick, game thread) reads the inputs and makes the game calls.
//
// The game has no firearm throw, so there is no READY step: the melee grip throw's rule (meleethrow_logic.h - Jay 2026-12-11 "Yes,
// forward or upward, fastest in last 100 ms") decided here alone:
//   - a press ARMS only if the pad thread found it FREE and a gun was in hand on the first tick its id is seen (a press that drew the
//     gun never throws) - one arm per press;
//   - while armed, the gun leaving the hand CANCELS;
//   - the let-go THROWS when the largest forward-or-up speed (mthrow::FwdUpSpeed, head-yaw frame) of the last kGripPeakWindowMs reaches
//     releaseSpeed (throw_release_speed), else it CANCELS. An unreadable grip counts as let go and never throws.
// The speed: the melee swing driver does not run with a gun drawn (DEV RUN SP2: "[SWING STATS] NO update calls for 7593 ms" with
// FireWeaponVis in the right hand), so it is measured here - the grip's app-space position against the newest earlier distinct sample
// at least spanMs older (melee_swing_window_ms, the swing detector's own minimum span), in the head-yaw frame.
#pragma once

#include "meleethrow_logic.h"   // kGripPress / kGripRelease / kGripPeakWindowMs / FwdUpSpeed
#include "swing_logic.h"        // swing::InHeadYawFrame

#include <cmath>

namespace dlvr {
namespace gthrow {

constexpr int    kPosRing = 64;        // >= 200 ms of samples up to 300 Hz
constexpr int    kSpeedRing = 32;      // >= 100 ms of speeds up to 300 Hz (as mthrow::kGripRing)
constexpr double kMaxSpanMs = 200.0;   // an earlier sample further back than this is a gap, not a velocity

struct Input {
    double   tMs = 0.0;           // monotonic ms
    bool     gunInHand = false;   // hand 0 holds a firearm, drawn in the RIGHT hand
    bool     gripOk = false;      // the right squeeze was readable
    float    grip = 0.0f;
    unsigned pressId = 0;         // the pad thread's current press (meleethrow GripThrowPressPoll); 0 = none yet
    bool     pressFree = false;
    bool     poseOk = false;      // the right grip AND the head pose read this tick
    float    p[3] = {};           // poseOk only: the grip position, APP space, metres
    float    hq[4] = {};          // poseOk only: the head orientation (x, y, z, w)
};

enum class Ev { None, Armed, Throw, Cancel, CancelNoGun };

inline const char* EvName(Ev e)
{
    switch (e) {
    case Ev::Armed:       return "ARMED";
    case Ev::Throw:       return "THROW";
    case Ev::Cancel:      return "CANCEL";
    case Ev::CancelNoGun: return "CANCEL (the gun left the hand)";
    default:              return "none";
    }
}

struct Step {
    Ev    ev = Ev::None;
    bool  armed = false;      // after this update
    bool  relValid = false;   // Throw / Cancel: a speed existed in the window and the grip was readable
    float relSpeed = 0.0f;    // relValid only: the peak forward-or-up speed, m/s
    float relAgeMs = -1.0f;   // relValid only: its age at the let-go
    float heldMs = 0.0f;      // events out of Armed: ms since the arm
};

class Machine {
public:
    Step Update(const Input& in, float releaseSpeed, double spanMs)
    {
        Step st{};
        // the grip's hysteresis - an unreadable grip counts as let go
        if (!in.gripOk) {
            down_ = false;
        } else if (!down_ && in.grip >= mthrow::kGripPress) {
            down_ = true;
        } else if (down_ && in.grip <= mthrow::kGripRelease) {
            down_ = false;
        }
        if (in.pressId != pressSeen_) {
            pressSeen_ = in.pressId;
            pressUsable_ = in.pressId != 0 && in.pressFree && in.gunInHand;
        }
        Sample(in, spanMs);
        if (!armed_) {
            if (down_ && pressUsable_ && in.gunInHand) {
                armed_ = true;
                pressUsable_ = false;   // one arm per press
                armMs_ = in.tMs;
                st.ev = Ev::Armed;
            }
        } else {
            st.heldMs = static_cast<float>(in.tMs - armMs_);
            if (!in.gunInHand) {
                armed_ = false;
                st.ev = Ev::CancelNoGun;
            } else if (!down_) {
                bool have = false;
                float peak = 0.0f;
                double peakMs = 0.0;
                for (int k = 0; k < spdN_; ++k) {
                    const double age = in.tMs - spdT_[k];
                    if (age < 0.0 || age > mthrow::kGripPeakWindowMs) { continue; }
                    if (!have || spdV_[k] > peak) {
                        have = true;
                        peak = spdV_[k];
                        peakMs = spdT_[k];
                    }
                }
                st.relValid = have && in.gripOk;
                if (st.relValid) {
                    st.relSpeed = peak;
                    st.relAgeMs = static_cast<float>(in.tMs - peakMs);
                }
                armed_ = false;
                st.ev = (st.relValid && st.relSpeed >= releaseSpeed) ? Ev::Throw : Ev::Cancel;
            }
        }
        st.armed = armed_;
        return st;
    }

    bool armed() const { return armed_; }

private:
    // One position per DISTINCT sample (a repeated pose is the same sample); a speed when an earlier sample is >= spanMs older.
    void Sample(const Input& in, double spanMs)
    {
        if (!in.poseOk || !std::isfinite(in.p[0]) || !std::isfinite(in.p[1]) || !std::isfinite(in.p[2])) {
            posN_ = 0;   // a pose loss breaks the history: no span across it
            return;
        }
        if (posN_ > 0) {
            const int last = (posHead_ + kPosRing - 1) % kPosRing;
            if (posP_[last][0] == in.p[0] && posP_[last][1] == in.p[1] && posP_[last][2] == in.p[2]) { return; }
        }
        posT_[posHead_] = in.tMs;
        posP_[posHead_][0] = in.p[0];
        posP_[posHead_][1] = in.p[1];
        posP_[posHead_][2] = in.p[2];
        posHead_ = (posHead_ + 1) % kPosRing;
        if (posN_ < kPosRing) { ++posN_; }
        // the newest earlier sample at least spanMs older (k = 0 is the sample just pushed)
        for (int k = 1; k < posN_; ++k) {
            const int i = (posHead_ + kPosRing - 1 - k) % kPosRing;
            const double dt = in.tMs - posT_[i];
            if (dt < spanMs) { continue; }
            if (dt > kMaxSpanMs || dt <= 0.0) { return; }
            const float s = static_cast<float>(1000.0 / dt);
            const swing::Vec3 v{ (in.p[0] - posP_[i][0]) * s, (in.p[1] - posP_[i][1]) * s, (in.p[2] - posP_[i][2]) * s };
            const swing::Vec3 hy = swing::InHeadYawFrame(in.hq[0], in.hq[1], in.hq[2], in.hq[3], v);
            spdT_[spdHead_] = in.tMs;
            spdV_[spdHead_] = mthrow::FwdUpSpeed(-hy.z, hy.y);   // head-yaw frame: -Z ahead, +Y up (swing_logic.h:52)
            spdHead_ = (spdHead_ + 1) % kSpeedRing;
            if (spdN_ < kSpeedRing) { ++spdN_; }
            return;
        }
    }

    bool     down_ = false;
    bool     armed_ = false;
    unsigned pressSeen_ = 0;
    bool     pressUsable_ = false;
    double   armMs_ = 0.0;
    double   posT_[kPosRing] = {};
    float    posP_[kPosRing][3] = {};
    int      posHead_ = 0;
    int      posN_ = 0;
    double   spdT_[kSpeedRing] = {};
    float    spdV_[kSpeedRing] = {};
    int      spdHead_ = 0;
    int      spdN_ = 0;
};

}  // namespace gthrow
}  // namespace dlvr
