#pragma once
#include "sgn/retail_race_hud.hpp"
#include <cstdint>

// The 449400 energy-ratio argument bundle shared by src/source_race_hud_draw.cpp and the two
// implementations of sgn_hud_energy_ratio_x87: src/source_race_hud_draw_x64.asm (Windows x64)
// and src/source_race_hud_draw_portable.cpp (porting macOS/Linux). Moved here from the anonymous
// namespace of source_race_hud_draw.cpp so that both declare the same type.
namespace sgn::retail::detail
{
struct SourceHudEnergyRatioArguments
{
    const float *energy;
    const float *capacity;
    const unsigned *selected;
    const float *threshold;
    float *ratio;
    std::uint32_t *captured_selected;
};
static_assert(sizeof(SourceHudEnergyRatioArguments) == 48);
} // namespace sgn::retail::detail
