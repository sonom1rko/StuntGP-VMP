#pragma once
// NEW (not in the 2001 game): what the LAN session (include/sgn/lan_session.hpp)
// tells code outside it, without linking it. Owner thread only.
namespace sgn::lan
{
// A LAN game is hosted or joined: the other PC needs this one to keep running,
// so losing the window focus does not stop the frame loop.
inline bool session_open{};
// A LAN race runs: the pause menu does not stop the race (the other player
// races on) and RESTART is not offered.
inline bool race_running{};
// The menu left the LAN game's pages (idle return to the title): the session
// says goodbye at the next menu frame.
inline bool close_requested{};
} // namespace sgn::lan
