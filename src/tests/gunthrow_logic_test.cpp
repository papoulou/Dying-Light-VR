// Standalone unit test for src_beta/src/ovr2xr/gunthrow_logic.h - NOT part of the DLL build (trace docs/traces/20261211_1656_gun_throw.md).
// Exit code = number of failures.
#include "gunthrow_logic.h"

#include <cmath>
#include <cstdio>

using namespace dlvr::gthrow;

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

constexpr double kDt = 1000.0 / 90.0;   // a 90 Hz tick, ms
constexpr float  kRel = 2.0f;           // throw_release_speed (Jay's disk value in RUN WF1's ARMED line: threshold 2.00)
constexpr double kSpan = 40.0;          // melee_swing_window_ms (RUN WF1: "configured minimum 40 ms")

// A scripted hand: position p0 + v * t (app space, m and m/s), head facing -Z (identity) unless hq is given.
struct Rig {
    Machine m;
    double  t = 1000.0;
    float   p[3] = { 0.0f, 1.2f, -0.3f };
    float   hq[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    unsigned press = 0;
    bool    free = true;
    bool    gun = true;
    bool    gripOk = true;
    bool    poseOk = true;
    float   grip = 0.0f;

    Step Tick(const float v[3])
    {
        t += kDt;
        for (int i = 0; i < 3; ++i) { p[i] += v[i] * static_cast<float>(kDt / 1000.0); }
        Input in;
        in.tMs = t;
        in.gunInHand = gun;
        in.gripOk = gripOk;
        in.grip = grip;
        in.pressId = press;
        in.pressFree = free;
        in.poseOk = poseOk;
        for (int i = 0; i < 3; ++i) { in.p[i] = p[i]; }
        for (int i = 0; i < 4; ++i) { in.hq[i] = hq[i]; }
        return m.Update(in, kRel, kSpan);
    }
    Step Still() { const float z[3] = { 0, 0, 0 }; return Tick(z); }
    // press the grip (a new pad-thread press id), returns the step of the press tick
    Step Press() { ++press; grip = 1.0f; return Still(); }
};

static const float kFwdFast[3] = { 0.0f, 0.0f, -4.0f };   // 4 m/s ahead (-Z)
static const float kFwdSlow[3] = { 0.0f, 0.0f, -1.0f };
static const float kUpFast[3] = { 0.0f, 4.0f, 0.0f };
static const float kDownFast[3] = { 0.0f, -4.0f, 0.0f };
static const float kBackFast[3] = { 0.0f, 0.0f, 4.0f };
static const float kSideFast[3] = { 4.0f, 0.0f, 0.0f };

static Step LetGo(Rig& r, const float v[3]) { r.grip = 0.0f; return r.Tick(v); }

static void FreePress_FastForward_Throws()
{
    Rig r;
    CHECK(r.Press().ev == Ev::Armed);
    for (int i = 0; i < 8; ++i) { CHECK(r.Tick(kFwdFast).ev == Ev::None); }
    const Step s = LetGo(r, kFwdFast);
    CHECK(s.ev == Ev::Throw);
    CHECK(s.relValid);
    CHECK(std::fabs(s.relSpeed - 4.0f) < 0.05f);
    CHECK(!r.m.armed());
}

static void FreePress_Slow_Cancels()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kFwdSlow); }
    const Step s = LetGo(r, kFwdSlow);
    CHECK(s.ev == Ev::Cancel);
    CHECK(s.relValid);
    CHECK(s.relSpeed < kRel);
}

static void PressNotFree_NeverArms()
{
    Rig r;
    r.free = false;
    CHECK(r.Press().ev == Ev::None);
    for (int i = 0; i < 8; ++i) { CHECK(r.Tick(kFwdFast).ev == Ev::None); }
    CHECK(LetGo(r, kFwdFast).ev == Ev::None);
}

static void PressStartedWithoutGun_NeverArms()
{
    Rig r;
    r.gun = false;
    r.Press();             // the press that draws the gun (no gun on its first tick)
    r.gun = true;          // the gun arrives mid-press
    for (int i = 0; i < 8; ++i) { CHECK(r.Tick(kFwdFast).ev == Ev::None); }
    CHECK(LetGo(r, kFwdFast).ev == Ev::None);
}

static void GunLeaves_WhileArmed_CancelsNoGun()
{
    Rig r;
    r.Press();
    r.Tick(kFwdFast);
    r.gun = false;
    CHECK(r.Tick(kFwdFast).ev == Ev::CancelNoGun);
    CHECK(!r.m.armed());
    r.gun = true;
    CHECK(LetGo(r, kFwdFast).ev == Ev::None);   // the same press never re-arms
}

static void OneArmPerPress()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 4; ++i) { r.Tick(kFwdSlow); }
    CHECK(LetGo(r, kFwdSlow).ev == Ev::Cancel);
    // the squeeze comes back with the SAME press id (the pad thread has not published a new one) - no arm
    r.grip = 1.0f;
    CHECK(r.Still().ev == Ev::None);
    CHECK(!r.m.armed());
    // a new press id arms again
    r.grip = 0.0f;
    r.Still();
    CHECK(r.Press().ev == Ev::Armed);
}

static void UpwardToss_Throws()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kUpFast); }
    CHECK(LetGo(r, kUpFast).ev == Ev::Throw);
}

static void Downward_Cancels()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kDownFast); }
    const Step s = LetGo(r, kDownFast);
    CHECK(s.ev == Ev::Cancel);
    CHECK(s.relValid && s.relSpeed < 0.01f);
}

static void Backward_Cancels()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kBackFast); }
    CHECK(LetGo(r, kBackFast).ev == Ev::Cancel);
}

static void Sideways_Cancels()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kSideFast); }
    CHECK(LetGo(r, kSideFast).ev == Ev::Cancel);
}

// The frame is the HEAD's yaw: facing -X (yaw +90 deg about +Y), a hand moving along -X is "ahead" and throws; along -Z it is
// sideways and cancels. With an identity head the same -X motion is sideways (Sideways_Cancels mirrors it).
static void HeadYaw_DefinesAhead()
{
    const float s45 = 0.70710678f;
    const float kMinusX[3] = { -4.0f, 0.0f, 0.0f };
    {
        Rig r;
        r.hq[1] = s45; r.hq[3] = s45;
        r.Press();
        for (int i = 0; i < 8; ++i) { r.Tick(kMinusX); }
        CHECK(LetGo(r, kMinusX).ev == Ev::Throw);
    }
    {
        Rig r;
        r.hq[1] = s45; r.hq[3] = s45;
        r.Press();
        for (int i = 0; i < 8; ++i) { r.Tick(kFwdFast); }
        CHECK(LetGo(r, kFwdFast).ev == Ev::Cancel);
    }
}

static void PeakOlderThan100ms_Cancels()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kFwdFast); }
    for (int i = 0; i < 16; ++i) { r.Still(); }   // ~178 ms still: the fast samples leave the 100 ms window
    // the let-go tick's own step spans back to the last distinct sample (~190 ms: the still ticks repeat one position) - a slow average
    CHECK(LetGo(r, kFwdFast).ev == Ev::Cancel);
}

static void PeakWithin100ms_Throws()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kFwdFast); }
    for (int i = 0; i < 4; ++i) { r.Still(); }    // ~44 ms of stop before the let-go: the peak is still in the window
    CHECK(LetGo(r, kSideFast).ev == Ev::Throw);    // the let-go tick itself moves sideways (adds no forward speed)
}

static void UnreadableGripAtLetGo_NeverThrows()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kFwdFast); }
    r.gripOk = false;
    const Step s = r.Tick(kFwdFast);
    CHECK(s.ev == Ev::Cancel);
    CHECK(!s.relValid);
}

static void PoseLoss_BreaksTheHistory()
{
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kFwdFast); }
    for (int i = 0; i < 12; ++i) { r.poseOk = false; r.Tick(kFwdFast); }   // > 100 ms without a pose
    r.poseOk = true;
    const Step s = LetGo(r, kFwdFast);   // one sample after the loss: no span, no speed in the window
    CHECK(s.ev == Ev::Cancel);
    CHECK(!s.relValid);
}

static void RepeatedPose_IsOneSample()
{
    // the same position fed every tick (the pose did not update) gives no speed of 0 to dilute a peak - it is skipped
    Rig r;
    r.Press();
    for (int i = 0; i < 8; ++i) { r.Tick(kFwdFast); }
    const float z[3] = { 0, 0, 0 };
    r.Tick(z);   // repeated pose (no motion = identical position)
    const Step s = LetGo(r, z);
    CHECK(s.ev == Ev::Throw);
    CHECK(std::fabs(s.relSpeed - 4.0f) < 0.05f);
}

int main()
{
    FreePress_FastForward_Throws();
    FreePress_Slow_Cancels();
    PressNotFree_NeverArms();
    PressStartedWithoutGun_NeverArms();
    GunLeaves_WhileArmed_CancelsNoGun();
    OneArmPerPress();
    UpwardToss_Throws();
    Downward_Cancels();
    Backward_Cancels();
    Sideways_Cancels();
    HeadYaw_DefinesAhead();
    PeakOlderThan100ms_Cancels();
    PeakWithin100ms_Throws();
    UnreadableGripAtLetGo_NeverThrows();
    PoseLoss_BreaksTheHistory();
    RepeatedPose_IsOneSample();
    std::printf("gunthrow_logic_test: %d failure(s)\n", g_fail);
    return g_fail;
}
