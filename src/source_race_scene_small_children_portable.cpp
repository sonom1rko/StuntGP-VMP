#include "sgn/source_race_scene_small_children_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/retail_lighting.hpp"
#include <bit>
#include <cmath>
#include <stdexcept>

// C++ form of src/source_race_scene_small_children_x64.asm, in instruction order.
namespace sgn::retail::portable_x87
{
namespace
{
const double scene_one = std::bit_cast<double>(0x3ff0000000000000ull);
const double scene_ambient_scale = std::bit_cast<float>(0x3b808081u);
const double scene_raster_max = std::bit_cast<float>(0x477f0000u); // 65280
const double scene_raster_min = std::bit_cast<float>(0x45000000u); // 2048
constexpr std::uint16_t capture_control = 0x027f;
constexpr std::uint16_t capture_status = 0x3000; // TOP 6

double load_value(const SourceSceneExtended80 *value) // FLD TBYTE PTR [RCX]
{
    double v;
    if (!load_f80_exact(value, 0, v))
        throw std::logic_error("80-bit POW transport value has no binary64 form");
    return v;
}
void capture(SourceScenePowerArguments *args, double base, double exponent) noexcept
{
    store_u16(args, 20, capture_control); // FNSTCW
    store_u16(args, 22, capture_status);  // FNSTSW
    store_f80(args, 0, exponent);         // FSTP TBYTE: ST0 is the exponent
    store_f80(args, 10, base);
}
double next_iteration(const std::uint64_t *iteration) noexcept // FLD QWORD; FADD QWORD [scene_one]
{
    return std::bit_cast<double>(*iteration) + scene_one;
}
} // namespace

void scene_ambient_4468b4(const std::uint32_t *values, void *ambient_light) noexcept
{
    const auto integer = [&](unsigned k) { return double(static_cast<std::int32_t>(values[k])); }; // FILD DWORD
    store_f32(ambient_light, 0, integer(0) * scene_ambient_scale);
    store_f32(ambient_light, 4, integer(1));
    store_f32(ambient_light, 8, integer(2));
    store_f32(ambient_light, 12, integer(3));
}
void scene_pow_capture64(SourceScenePowerArguments *args, const std::uint64_t *base, const std::uint64_t *exponent) noexcept
{
    capture(args, std::bit_cast<double>(*base), std::bit_cast<double>(*exponent));
}
void scene_pow_capture32(SourceScenePowerArguments *args, const std::uint64_t *base, const float *exponent) noexcept
{
    capture(args, std::bit_cast<double>(*base), double(*exponent));
}
void scene_pow_reciprocal(const SourceSceneExtended80 *value, float *reciprocal)
{
    *reciprocal = round_f32(scene_one / load_value(value)); // FDIVR QWORD [scene_one]
}
void scene_pow_raster(const SourceSceneExtended80 *value, const float *reciprocal, std::uint32_t *target,
                      std::uint64_t *iteration)
{
    double t = load_value(value) * double(*reciprocal) * scene_raster_max;
    if (!(t >= scene_raster_min)) // FCOM min; TEST AH,1; JZ high: below or unordered takes min
        t = scene_raster_min;
    else if (t > scene_raster_max) // FCOM max; TEST AH,41h; JNZ convert
        t = scene_raster_max;
    // 462860 under a chop control word: low DWORD of the signed 64-bit result (t is in [2048, 65280]).
    const auto low = static_cast<std::uint32_t>(static_cast<std::int64_t>(std::trunc(t)));
    const double next = next_iteration(iteration);
    *target = low; // 422405 before the counter store 422410
    *iteration = std::bit_cast<std::uint64_t>(next);
}
void scene_pow_curve(const SourceSceneExtended80 *value, const float *reciprocal, float *target, std::uint64_t *iteration)
{
    *target = round_f32(load_value(value) * double(*reciprocal));
    *iteration = std::bit_cast<std::uint64_t>(next_iteration(iteration));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_race_scene_small_children.cpp declares
// (with the same parameter types, and like there without noexcept).
namespace px = sgn::retail::portable_x87;
using sgn::retail::SourceSceneExtended80;
using sgn::retail::SourceScenePowerArguments;
extern "C" void sgn_scene_ambient_4468b4(const std::uint32_t *values, sgn::retail::RetailAmbientLight *light)
{
    px::scene_ambient_4468b4(values, light);
}
extern "C" void sgn_scene_pow_capture64(SourceScenePowerArguments *args, const std::uint64_t *base,
                                        const std::uint64_t *exponent)
{
    px::scene_pow_capture64(args, base, exponent);
}
extern "C" void sgn_scene_pow_capture32(SourceScenePowerArguments *args, const std::uint64_t *base, const float *exponent)
{
    px::scene_pow_capture32(args, base, exponent);
}
extern "C" void sgn_scene_pow_reciprocal(const SourceSceneExtended80 *value, float *reciprocal)
{
    px::scene_pow_reciprocal(value, reciprocal);
}
extern "C" void sgn_scene_pow_raster(const SourceSceneExtended80 *value, const float *reciprocal, std::uint32_t *target,
                                     std::uint64_t *iteration)
{
    px::scene_pow_raster(value, reciprocal, target, iteration);
}
extern "C" void sgn_scene_pow_curve_first(const SourceSceneExtended80 *value, const float *reciprocal, float *target,
                                          std::uint64_t *iteration)
{
    px::scene_pow_curve(value, reciprocal, target, iteration);
}
extern "C" void sgn_scene_pow_curve_second(const SourceSceneExtended80 *value, const float *reciprocal, float *target,
                                           std::uint64_t *iteration)
{
    px::scene_pow_curve(value, reciprocal, target, iteration);
}
#endif
