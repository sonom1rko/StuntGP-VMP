#pragma once
// NEW (not in the 2001 game): the LAN lockstep inside the race scene, see
// include/sgn/lan_session.hpp. Inactive (no effect) outside a LAN race.
namespace sgn::retail
{
struct RaceSessionState;
struct VehicleRandom;
// Every menu frame: the LAN session answers and keeps the lobby current on
// every page (track and car choice, tournament settings, standings).
void lan_poll_menu_frame();
// After the per-frame input dispatch: the local player's freshly read controls
// (none while this PC shows the pause menu: the car rolls on without them).
void lan_capture_local_controls(RaceSessionState &);
// Before a race step: true while the other PC's controls for that step are
// still missing (the frame then ends and the step waits for the next frame).
bool lan_step_must_wait(RaceSessionState &);
// After the frame's steps: this PC is behind the host and the next step's
// controls are here, so one more step runs at once.
bool lan_step_catches_up(RaceSessionState &);
// The pause gate stopped this step only because this PC shows the pause menu:
// in a LAN race the step runs anyway, the other player races on.
bool lan_runs_while_paused(RaceSessionState &);
// In the race drawing, after the split views: the controller whose view and
// HUD this PC shows (see LanDrawGuard).
void lan_keep_local_view(RaceSessionState &);
// At the start of a running race step: both players' controls for this step,
// and at the first step the agreed random seed and step counter.
void lan_apply_step(RaceSessionState &, VehicleRandom &);
// Around a race frame's drawing: the drawing runs once per frame, and frames
// fall between steps differently on each PC, yet it writes into the cars'
// state (distant cars' brake signals, 413CE0) and draws random numbers. In a
// LAN race the cars' physical state and the random stream are put back after
// the drawing, so only the steps change them.
// Each PC also draws only its own player's view, full screen: the race keeps
// its two-player split (the same on both PCs) and only the drawing sees one
// view of the local controller.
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
