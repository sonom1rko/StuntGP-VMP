#pragma once
// NEW (not in the 2001 game): the LAN lockstep inside the race scene, see
// include/sgn/lan_session.hpp. Inactive (no effect) outside a LAN race.
namespace sgn::retail
{
struct RaceSessionState;
struct VehicleRandom;
// After the per-frame input dispatch: the local player's freshly read controls.
void lan_capture_local_controls(RaceSessionState &);
// Before a race step: true while the other PC's controls for that step are
// still missing (the frame then ends and the step waits for the next frame).
// Never waits while this PC is paused, so the pause menu stays usable.
bool lan_step_must_wait(RaceSessionState &);
// At the start of a running race step: both players' controls for this step,
// and at the first step the agreed random seed and step counter.
void lan_apply_step(RaceSessionState &, VehicleRandom &);
// Around a race frame's drawing: the drawing runs once per frame, and frames
// fall between steps differently on each PC, yet it writes into the cars'
// state (distant cars' brake signals, 413CE0) and draws random numbers. In a
// LAN race the cars' physical state and the random stream are put back after
// the drawing, so only the steps change them.
class LanDrawGuard
{
    RaceSessionState &state_;
    VehicleRandom &random_;
    struct Saved;
    Saved *saved_{};

  public:
    LanDrawGuard(RaceSessionState &, VehicleRandom &);
    ~LanDrawGuard();
    LanDrawGuard(const LanDrawGuard &) = delete;
    LanDrawGuard &operator=(const LanDrawGuard &) = delete;
};
} // namespace sgn::retail
