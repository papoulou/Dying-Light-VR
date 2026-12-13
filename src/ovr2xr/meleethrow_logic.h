// Melee throw (VR gesture) - docs/superpowers/specs/2026-09-30-melee-throw-design.md §3 / §3a.
// The decision only: no OpenXR, no Windows, no logging, so src/src/tests/meleethrow_logic_test.cpp compiles it alone.
// meleethrow.cpp reads the inputs, makes the game calls this asks for, and logs [THROW].
#pragma once

#include <cmath>

namespace dlvr {
namespace mthrow {

struct Params {
    float heightY;       // throw_height_y: READY needs the grip's head-yaw-frame Y >= this (metres, +Y up) - TRIGGER only
    float trigPress;     // throw_trig_press: the trigger counts as pulled at >= this
    float trigRelease;   // throw_trig_release: ... and as let go at <= this (no change in between)
    float releaseSpeed;  // throw_release_speed: forward speed (m/s) at the let-go that makes it a THROW (trigger AND grip)
    float holdoffMs;     // throw_swing_holdoff_ms: the swing stays muted this long after a throw
    float maxVelAgeMs;   // the newest valid forward speed must be at most this old at the let-go, else CANCEL
    bool  gripEnable = false;   // weapon_throw_grip: the right grip is a second arming source (plan 2026-12-11 Task 3)
};

// The source that armed the machine (plan 2026-12-11-weapon-throw-catch Task 3; spec §6.1). Only the ARMED source's let-go decides.
enum class Source { None, Trigger, Grip };

// The right grip's hysteresis: the vr_grip threshold (ovr2xr.cpp, kGripThreshold 0.5) to press, 0.4 to let go.
constexpr float kGripPress = 0.5f;
constexpr float kGripRelease = 0.4f;

// The GRIP let-go's speed (Jay 2026-12-11 after RUN GT1: "Yes, forward or upward, fastest in last 100 ms"; trace
// 20261211_1250): the hand's speed along forward (-Z head-yaw) and up (+Y), each counted only when positive (down / back count 0,
// sideways is not counted), the LARGEST in the last kGripPeakWindowMs before and including the let-go frame. The trigger's let-go
// is unchanged (forward at the let-go frame, maxVelAgeMs).
constexpr double kGripPeakWindowMs = 100.0;
constexpr int    kGripRing = 32;   // >= 100 ms of frames up to 300 Hz

inline float FwdUpSpeed(float fwd, float up)
{
    const float f = fwd > 0.0f ? fwd : 0.0f;
    const float u = up > 0.0f ? up : 0.0f;
    return std::sqrt(f * f + u * u);
}

struct Input {
    double tMs = 0.0;           // monotonic ms
    bool   meleeInHand = false; // the right hand holds class WeaponVis
    bool   triggerOk = false;   // the VR trigger was readable this frame
    float  trigger = 0.0f;
    bool   poseOk = false;      // head AND right grip valid
    float  handY = 0.0f;        // poseOk only: the grip's Y in the head-yaw frame
    bool   fwdValid = false;    // the swing detector produced a velocity this frame
    float  fwdSpeed = 0.0f;     // fwdValid only: its forward (-Z head-yaw) component, m/s
    float  upSpeed = 0.0f;      // fwdValid only: its upward (+Y head-yaw) component, m/s - the GRIP let-go only
    bool   flag = false;        // WeaponMeleeController+788 as read this frame
    // The right grip (gripEnable only). gripPressId / gripPressFree = the pad thread's verdict on the CURRENT press (a new id per
    // rising edge; free = no other grip consumer owned it at its start). A press arms only if it was free AND the melee weapon was
    // in hand on the first frame its id is seen here - so a press that drew the weapon from a holster never throws.
    bool     gripOk = false;
    float    grip = 0.0f;
    unsigned gripPressId = 0;
    bool     gripPressFree = false;
};

enum class State { Idle, Readying, Ready, Holdoff, WaitRelease };
enum class Event { None, Readying, Ready, AlreadyReady, Refused, Lost, Throw, Cancel, CancelNoMelee };

struct Step {
    Event ev = Event::None;
    State state = State::Idle;  // after this update
    bool  sendReady = false;    // driver: 276 presses one at a time until +788 reads 1, at most 2
    bool  sendCancel = false;   // driver: ONE 276 press, only if +788 reads 1 at that instant
    bool  sendThrow = false;    // driver: CanReadRightInput, then OnRightAttack if it said yes
    bool  muteSwing = false;    // driver: no B1 hit this frame
    bool  relValid = false;     // Throw / Cancel: a fresh forward speed existed at the let-go
    float relSpeed = 0.0f;      // relValid only
    float relAgeMs = -1.0f;     // relValid only: its age
    float readyMs = 0.0f;       // events out of Readying / Ready: ms since READYING began
    Source src = Source::None;  // events of an armed cycle (Readying .. Throw / Cancel / Lost / Refused): the source that armed it
};

inline const char* EventName(Event e)
{
    switch (e) {
    case Event::Readying:      return "READYING";
    case Event::Ready:         return "READY";
    case Event::AlreadyReady:  return "READY (already)";
    case Event::Refused:       return "REFUSED";
    case Event::Lost:          return "LOST";
    case Event::Throw:         return "THROW";
    case Event::Cancel:        return "CANCEL";
    case Event::CancelNoMelee: return "CANCEL (melee left the hand)";
    default:                   return "none";
    }
}

class Machine {
public:
    Step Update(const Input& in, const Params& p)
    {
        Step st{};
        // Trigger hysteresis. An unreadable trigger counts as let go - and can never throw (relValid needs triggerOk).
        const bool wasDown = down_;
        if (!in.triggerOk) {
            down_ = false;
        } else if (!down_ && in.trigger >= p.trigPress) {
            down_ = true;
        } else if (down_ && in.trigger <= p.trigRelease) {
            down_ = false;
        }
        const bool letGo = wasDown && !down_;
        // The grip's hysteresis (plan 2026-12-11 Task 3). An unreadable grip counts as let go - and can never throw.
        const bool gWasDown = gdown_;
        if (!in.gripOk) {
            gdown_ = false;
        } else if (!gdown_ && in.grip >= kGripPress) {
            gdown_ = true;
        } else if (gdown_ && in.grip <= kGripRelease) {
            gdown_ = false;
        }
        const bool gLetGo = gWasDown && !gdown_;
        // A new press id: usable only if the pad thread found it free AND the weapon is in hand now (its first frame here).
        if (in.gripPressId != pressSeen_) {
            pressSeen_ = in.gripPressId;
            pressUsable_ = in.gripPressFree && in.meleeInHand;
        }
        // "Still held" for every WaitRelease decision: either source (the grip only while enabled - so with gripEnable false this is
        // exactly down_, today's test).
        const bool anyDown = down_ || (p.gripEnable && gdown_);
        // The armed source's own state (Trigger unless the grip armed this cycle).
        const bool armedGrip = src_ == Source::Grip;
        const bool armedLetGo = armedGrip ? gLetGo : letGo;
        const bool armedOk = armedGrip ? in.gripOk : in.triggerOk;
        if (in.fwdValid) {
            lastFwd_ = in.fwdSpeed;
            lastFwdMs_ = in.tMs;
            haveFwd_ = true;
            ringT_[ringHead_] = in.tMs;
            ringV_[ringHead_] = FwdUpSpeed(in.fwdSpeed, in.upSpeed);
            ringHead_ = (ringHead_ + 1) % kGripRing;
            if (ringN_ < kGripRing) { ++ringN_; }
        }

        switch (state_) {
        case State::Idle: {
            // Trigger held, melee in hand, hand above the line - whichever happens last.
            const bool trigArm = down_ && in.meleeInHand && in.poseOk && in.handY >= p.heightY;
            // The grip: enabled, held, its press usable, melee in hand. No height line (the grip throw arms at any height).
            const bool gripArm = !trigArm && p.gripEnable && gdown_ && pressUsable_ && in.meleeInHand;
            if (trigArm || gripArm) {
                src_ = trigArm ? Source::Trigger : Source::Grip;
                if (gripArm) { pressUsable_ = false; }   // one arm per press
                readyStartMs_ = in.tMs;
                if (in.flag) {
                    state_ = State::Ready;   // a 276 now would toggle it OFF (INV-313)
                    st.ev = Event::AlreadyReady;
                } else {
                    state_ = State::Readying;
                    st.sendReady = true;
                    st.ev = Event::Readying;
                }
            }
            break;
        }
        case State::Readying:
            st.readyMs = static_cast<float>(in.tMs - readyStartMs_);
            if (in.flag) {
                state_ = State::Ready;
                st.ev = Event::Ready;
            } else {
                state_ = anyDown ? State::WaitRelease : State::Idle;
                st.ev = Event::Refused;
            }
            break;
        case State::Ready:
            st.readyMs = static_cast<float>(in.tMs - readyStartMs_);
            if (!in.flag) {
                // The game cleared it. Send nothing: a 276 while clear only stamps the tap time (INV-313).
                state_ = anyDown ? State::WaitRelease : State::Idle;
                st.ev = Event::Lost;
            } else if (!in.meleeInHand) {
                st.sendCancel = true;   // no timeout in the game - never leave it ready
                state_ = anyDown ? State::WaitRelease : State::Idle;
                st.ev = Event::CancelNoMelee;
            } else if (armedLetGo) {
                if (armedGrip) {
                    // The grip: the largest forward-or-up speed in the last 100 ms (this frame included).
                    bool have = false;
                    float peak = 0.0f;
                    double peakMs = 0.0;
                    for (int k = 0; k < ringN_; ++k) {
                        const double age = in.tMs - ringT_[k];
                        if (age < 0.0 || age > kGripPeakWindowMs) { continue; }
                        if (!have || ringV_[k] > peak) {
                            have = true;
                            peak = ringV_[k];
                            peakMs = ringT_[k];
                        }
                    }
                    st.relValid = have && armedOk;
                    if (st.relValid) {
                        st.relSpeed = peak;
                        st.relAgeMs = static_cast<float>(in.tMs - peakMs);
                    }
                } else {
                    const double age = haveFwd_ ? in.tMs - lastFwdMs_ : -1.0;
                    st.relValid = haveFwd_ && armedOk && age >= 0.0 && age <= p.maxVelAgeMs;
                    if (st.relValid) {
                        st.relSpeed = lastFwd_;
                        st.relAgeMs = static_cast<float>(age);
                    }
                }
                if (st.relValid && st.relSpeed >= p.releaseSpeed) {
                    st.sendThrow = true;
                    holdEndMs_ = in.tMs + p.holdoffMs;
                    state_ = State::Holdoff;
                    st.ev = Event::Throw;
                } else {
                    // Jay 2026-09-30: ANY let-go without throw speed cancels, including before the motion starts.
                    st.sendCancel = true;
                    state_ = State::Idle;
                    st.ev = Event::Cancel;
                }
            }
            break;
        case State::Holdoff:
            if (in.tMs >= holdEndMs_) { state_ = anyDown ? State::WaitRelease : State::Idle; }
            break;
        case State::WaitRelease:
            if (!anyDown) { state_ = State::Idle; }
            break;
        }
        if (st.ev != Event::None) { st.src = src_; }
        st.state = state_;
        st.muteSwing = state_ == State::Readying || state_ == State::Ready || state_ == State::Holdoff;
        return st;
    }

    State state() const { return state_; }

private:
    State  state_ = State::Idle;
    bool   down_ = false;
    bool   haveFwd_ = false;
    float  lastFwd_ = 0.0f;
    double lastFwdMs_ = 0.0;
    double readyStartMs_ = 0.0;
    double holdEndMs_ = 0.0;
    // The grip source (plan 2026-12-11 Task 3).
    bool     gdown_ = false;
    Source   src_ = Source::None;
    unsigned pressSeen_ = 0;
    bool     pressUsable_ = false;
    // The grip let-go's samples (trace 20261211_1250): {tMs, FwdUpSpeed} of the last kGripRing frames with a velocity.
    double ringT_[kGripRing] = {};
    float  ringV_[kGripRing] = {};
    int    ringHead_ = 0;
    int    ringN_ = 0;
};

// ---- FAST RELEASE (Jay 2026-11-11: "a - release on let go, every weapon") ----
// OUR gamedll 97046bba, re_analysis/throw7_delay_ours.c + throw4 / throw5. After OnRightAttack the throw waits twice:
//   (1) START: sub_180DC3650 starts the queued hit +284 only once  now - +716 > sub_180DBDC80  (= float +904[type] while
//       +804 is 0, which +DB3DC0 sets at OnRightAttack). FastBackdate moves +716 back by that delay (+ a margin), so the
//       throw starts on the next update with every other start condition of the game's still applied. The margin stays
//       well inside the game's own drop window (DB1D10:1886, the queued hit is dropped once elapsed > delay + 0.15 s).
//   (2) RELEASE: in state 18/19 slot 10 sets BYTE +1626 at the state's first event time (table +1088, 5 floats per state);
//       the slot-16 update then runs the release ONCE (sub_180DBC0B0, guarded by +1608 == 0). FastTracker decides when
//       WE set +1626: the throw has started (state 18/19), nothing released yet (+1608 0, +1626 0), and the launch point
//       +324 is already filled by the game's own state-18/19 per-frame (sub_180DC3970) - without it state 19's release
//       would launch from an unset point (throw5:224-235).
// Pure decisions only: meleethrow.cpp reads the fields and does the writes.

constexpr double kFastTimeoutMs = 1500.0;   // armed but no throw state within this: give up (the game keeps its own path)
constexpr float  kFastMaxDelayS = 5.0f;     // a start delay above this is not a value we understand: refuse, write nothing

inline bool FastIsThrowState(int s) { return s == 18 || s == 19; }

// The new +716 stamp. False (write nothing) when the stamp is unset (the game's -1.0) or either value is not sane.
inline bool FastBackdate(float stamp, float delayS, float marginS, float* out)
{
    if (!(stamp >= 0.0f) || !(delayS == delayS) || delayS > kFastMaxDelayS) { return false; }   // NaN fails both tests
    const float d = delayS > 0.0f ? delayS : 0.0f;
    *out = stamp - d - marginS;
    return true;
}

struct FastObs {
    int  state = -1;         // +0x110
    int  nextHit = -1;       // +284
    int  count1608 = 0;      // +1608: the release / event counter (0 = not released)
    bool rel1626 = false;    // BYTE +1626: the game's own release request
    bool launchSet = false;  // the launch point +324 is not (0,0,0)
};

enum class FastEv { None, Started, Released, GameReleased, Dropped, Timeout, NotThrow, Ended };

inline const char* FastEvName(FastEv e)
{
    switch (e) {
    case FastEv::None: return "NONE";
    case FastEv::Started: return "STARTED";
    case FastEv::Released: return "RELEASED";
    case FastEv::GameReleased: return "GAME RELEASED";
    case FastEv::Dropped: return "DROPPED";
    case FastEv::Timeout: return "TIMEOUT";
    case FastEv::NotThrow: return "NOT A THROW";
    case FastEv::Ended: return "ENDED";
    }
    return "?";
}

struct FastStep {
    FastEv ev = FastEv::None;
    bool   writeRelease = false;  // set BYTE +1626 = 1 now
    double startMs = 0.0;         // when the throw state was first seen (valid from Started on)
};

class FastTracker {
public:
    void Arm(double tMs) { armed_ = true; inThrow_ = false; armMs_ = tMs; startMs_ = 0.0; }
    bool active() const { return armed_; }

    FastStep Step(double tMs, const FastObs& o)
    {
        FastStep st;
        if (!armed_) { return st; }
        if (!inThrow_) {
            if (FastIsThrowState(o.state)) {
                inThrow_ = true;
                startMs_ = tMs;
                st.ev = FastEv::Started;
            } else if (o.state != -1) {
                armed_ = false;
                st.ev = FastEv::NotThrow;
                return st;
            } else if (o.nextHit == -1) {
                armed_ = false;
                st.ev = FastEv::Dropped;
                return st;
            } else if (tMs - armMs_ > kFastTimeoutMs) {
                armed_ = false;
                st.ev = FastEv::Timeout;
                return st;
            } else {
                return st;
            }
        }
        st.startMs = startMs_;
        if (!FastIsThrowState(o.state)) {
            armed_ = false;
            st.ev = FastEv::Ended;
            return st;
        }
        if (o.count1608 != 0 || o.rel1626) {
            armed_ = false;
            st.ev = FastEv::GameReleased;
            return st;
        }
        if (o.launchSet) {
            armed_ = false;
            st.ev = FastEv::Released;
            st.writeRelease = true;
        }
        return st;
    }

private:
    bool   armed_ = false;
    bool   inThrow_ = false;
    double armMs_ = 0.0;
    double startMs_ = 0.0;
};

}  // namespace mthrow
}  // namespace dlvr
