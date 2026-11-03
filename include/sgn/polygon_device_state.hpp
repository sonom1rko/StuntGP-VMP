#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace sgn
{
// New platform state. No implicit retail device defaults: initialization must
// provide every state consumed by a draw, through the actual source API trace.
// (Fase 4.1: moved unchanged from polygon_d3d12.hpp so that API-neutral code can use it.)
struct PolygonDeviceState
{
    std::array<std::optional<std::uint32_t>, 256> render;
    std::array<std::array<std::optional<std::uint32_t>, 32>, 2> stage;
    std::array<std::optional<std::uint32_t>, 2> texture;
};
} // namespace sgn
