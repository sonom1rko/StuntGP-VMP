#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_cold_vehicle_state_x64.asm
// (40A3E9, 40A160, 40A71B, 40A78B, 40A82D).
namespace sgn::retail::portable_x87
{
namespace
{
const double cold_step = std::bit_cast<float>(0x3cb66666u);
const double cold_step_decrement = std::bit_cast<double>(0x3f50000000000000ull);
const double cold_negative_step = std::bit_cast<float>(0xbb23d70au);
const double cold_late_decrement = std::bit_cast<float>(0x399d4952u);
} // namespace
std::uint32_t cold_template_40a3e9(const void *source, void *const *destinations, const void *name,
                                   std::uint32_t extent) noexcept
{
    const double x = load_f32(source, 0); // FLD precedes the copy
    for (unsigned i = 0; i < 20; ++i)
    {
        std::uint32_t word;
        std::memcpy(&word, static_cast<const std::uint8_t *>(source) + 4 * i, sizeof word);
        std::memcpy(destinations[i], &word, sizeof word);
    }
    store_f32(destinations[8], 0, x + load_f32(source, 32));
    store_f32(destinations[9], 0, load_f32(destinations[1], 0) + load_f32(destinations[9], 0));
    const double z = load_f32(destinations[2], 0); // loaded before the name scan
    const auto *bytes = static_cast<const std::uint8_t *>(name);
    for (std::uint32_t i = 0;; ++i)
    {
        if (i >= extent)
            return 0; // boundary: no Z store
        if (bytes[i] == 0)
        {
            store_f32(destinations[10], 0, z + load_f32(destinations[10], 0));
            return i + 1; // scanned bytes including the NUL
        }
    }
}
void cold_torque_40a160(float *out) noexcept
{
    double total = 0.0, step = cold_step;
    for (unsigned i = 0; i < 128; ++i)
    {
        // FSQRT of a negative total is invalid: the x87 indefinite (binary32 0xFFC00000).
        out[i] = total < 0.0 ? std::bit_cast<float>(0xffc00000u) : round_f32(std::sqrt(total));
        total += step; // FLD ST(0); FADDP ST(2),ST(0): total + step
        if (i <= 32)
            continue;
        if (i < 64)
        {
            step -= cold_step_decrement;
            if (!(step >= 0.0)) // C0: < and unordered
                step = cold_negative_step;
        }
        if (i > 76)
            step -= cold_late_decrement;
    }
}
void cold_turbo_40a71b(float *out) noexcept
{
    for (unsigned i = 0; i < 128; ++i)
        out[i] = round_f32(double(i) * double(std::bit_cast<float>(0x3c000000u)));
}
void cold_launch_40a78b(const float *value, float *out) noexcept
{
    *out = round_f32(double(*value) * double(std::bit_cast<float>(0x41c80000u)));
}
void cold_friction_40a82d(float *out) noexcept
{
    for (unsigned i = 0; i < 128; ++i)
        out[i] = double(i) < double(std::bit_cast<float>(0x424ccccdu)) ? 1.0f : std::bit_cast<float>(0x3ecccccdu);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" std::uint32_t sgn_cold_template_40a3e9(const void *source, void *const *destinations, const void *name,
                                                  std::uint32_t extent) noexcept
{
    return px::cold_template_40a3e9(source, destinations, name, extent);
}
extern "C" void sgn_cold_torque_40a160(float *out) noexcept { px::cold_torque_40a160(out); }
extern "C" void sgn_cold_turbo_40a71b(float *out) noexcept { px::cold_turbo_40a71b(out); }
extern "C" void sgn_cold_launch_40a78b(const float *value, float *out) noexcept { px::cold_launch_40a78b(value, out); }
extern "C" void sgn_cold_friction_40a82d(float *out) noexcept { px::cold_friction_40a82d(out); }
#endif
