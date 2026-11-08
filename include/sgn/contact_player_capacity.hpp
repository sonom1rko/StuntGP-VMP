#pragma once
namespace sgn::retail::contact::player
{
// The original game has four controllers. NEW (LAN, six players): room for six;
// Controls::count is the number in use, four except in a LAN race with more
// players, so every original loop over four controllers stays as it was.
inline constexpr unsigned controller_capacity = 6;
} // namespace sgn::retail::contact::player
