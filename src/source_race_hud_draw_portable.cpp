#include "sgn/source_race_hud_draw_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_hud_draw_x64.asm, in
// instruction order. Register values are binary64 (53-bit precision control); comparisons
// follow the FCOM/FNSTSW tests ("TEST AH,41h; JNZ" taken for <, = and unordered, "TEST AH,1;
// JNZ" for < and unordered, "TEST AH,40h; JNZ" for = and unordered).
namespace sgn::retail::portable_x87
{
namespace
{
const double hud_zero = std::bit_cast<float>(0x00000000u);
const double hud_hundred = std::bit_cast<float>(0x42c80000u);
const double hud_hundredth = std::bit_cast<float>(0x3c23d70au);
const double hud_clamp_high = std::bit_cast<float>(0x43000000u); // 128
const double hud_clamp_low = std::bit_cast<float>(0xc3000000u);  // -128
const double hud_phase_scale = std::bit_cast<float>(0x43480000u);
const double hud_volume_scale = std::bit_cast<float>(0x43800000u);
const double hud_volume_bias = std::bit_cast<float>(0x42000000u);
const double hud_energy_width = std::bit_cast<float>(0x42bccccdu);
const double hud_energy_margin = std::bit_cast<float>(0x41600000u);
const double hud_four = std::bit_cast<float>(0x40800000u);
const double hud_energy_x = std::bit_cast<float>(0x42333333u);
const double hud_energy_y = std::bit_cast<float>(0x42a4cccdu);
const double hud_energy_y_inset = std::bit_cast<float>(0x3fc00000u);
const double hud_notice_speed = std::bit_cast<float>(0x40aaaaabu);
const double hud_notice_offset = std::bit_cast<float>(0x42840000u);
const double hud_notice_second_x = std::bit_cast<float>(0x440f8000u);
const double hud_finish_y = std::bit_cast<float>(0x42acccccu);
const double hud_start_y = std::bit_cast<float>(0x42cccccdu);
const double hud_wrong_offset = std::bit_cast<float>(0x42a00000u);
const double hud_notice_base = std::bit_cast<float>(0x43f00000u);

void store_u32(void *base, std::size_t offset, std::uint32_t value) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
std::int32_t load_i32(const void *base, std::size_t offset) noexcept
{
    std::int32_t value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
// hud_ftol (462860 under a chop control word): FISTP QWORD, low DWORD; NaN and out of range
// store the integer indefinite 0x8000000000000000 (low DWORD 0).
std::uint32_t ftol_low(double value) noexcept
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
void notice_tail(void *record, std::uint32_t texture) noexcept
{
    store_u32(record, 40, 0x0fu);
    store_u32(record, 44, 0x48u);
    store_u32(record, 48, texture);
}
} // namespace

void hud_layout(const float *value, const float *countdown, const void *input, void *output) noexcept
{
    double v = double(*value) + double(*countdown);
    if (v > hud_hundred) // TEST AH,41h; JNZ scaled: <, = and unordered keep the sum
        v = hud_hundred;
    store_f32(output, 16, double(load_i32(input, 8)) * v * hud_hundredth + load_f32(input, 0));
    store_f32(output, 20, double(load_i32(input, 12)) * v * hud_hundredth + load_f32(input, 4));
}

std::uint32_t hud_displacement(const float *displacement, void *layouts, const unsigned *selected) noexcept
{
    float x;
    std::memcpy(&x, displacement, sizeof x); // 44AC9F: the X word, copied unchanged to [RSP]
    double y = load_f32(displacement, 4);
    if (double(x) > hud_clamp_high)
        x = std::bit_cast<float>(0x43000000u);
    else if (!(double(x) >= hud_clamp_low)) // < and unordered
        x = std::bit_cast<float>(0xc3000000u);
    if (y > hud_clamp_high)
        y = hud_clamp_high;
    else if (!(y >= hud_clamp_low))
        y = hud_clamp_low;
    const auto owner = *selected; // 44AD0A: read after both clamps
    if (owner >= 4)
        return 0; // NEW host failure epilogue, no store
    auto *element = static_cast<std::uint8_t *>(layouts) + std::size_t(owner) * 628;
    for (unsigned k = 0; k < 7; ++k, element += 24)
    {
        store_f32(element, 16, double(x) + load_f32(element, 16));
        store_f32(element, 20, y + load_f32(element, 20));
    }
    return 1;
}

std::uint32_t hud_energy_ratio(const detail::SourceHudEnergyRatioArguments *arguments) noexcept
{
    const auto &a = *arguments;
    const double energy = *a.energy;
    if (energy == hud_zero || std::isnan(energy)) // TEST AH,40h: C3 is set for = and unordered
        return 0;
    const double ratio = double(*a.energy) / double(*a.capacity);
    *a.captured_selected = *a.selected; // 449413
    *a.ratio = round_f32(ratio);       // 449419 FST, the comparison uses the unrounded value
    return ratio >= double(*a.threshold) ? 2 : 1;
}

std::uint32_t hud_energy_phase(const float *energy) noexcept
{
    return ftol_low(double(*energy) * hud_phase_scale);
}

std::uint32_t hud_energy_volume(const float *energy, const float *previous) noexcept
{
    return ftol_low((double(*energy) - double(*previous)) * hud_volume_scale + hud_volume_bias);
}

void hud_energy_draw(void *record, const float *ratio, const void *element0) noexcept
{
    const double width = double(*ratio) * hud_energy_width;
    store_u32(record, 0, 6);
    store_u32(record, 76, 0);
    store_u32(record, 80, 0);
    const double right = width + hud_energy_margin;
    store_u32(record, 84, 0);
    store_u32(record, 88, 0x442a0000u);
    store_u32(record, 96, 0);
    store_u32(record, 104, 0x442a0000u);
    store_u32(record, 112, 0x41666667u);
    store_u32(record, 120, 0x44390000u);
    store_f32(record, 92, right); // FST
    store_u32(record, 124, 0);
    store_u32(record, 128, 0x41666667u);
    store_u32(record, 132, 0);
    store_u32(record, 136, 0x44390000u);
    store_u32(record, 12, 0x3f51eb85u);
    store_u32(record, 16, 0x42bccccdu);
    store_f32(record, 100, right * hud_four);
    store_u32(record, 20, 0x41666667u);
    store_u32(record, 40, 0x0bu);
    store_f32(record, 108, width); // FST
    store_u32(record, 44, 0x20u);
    store_f32(record, 116, width * hud_four);
    store_f32(record, 4, load_f32(element0, 16) + hud_energy_x);
    store_f32(record, 8, load_f32(element0, 20) + hud_energy_y - hud_energy_y_inset);
}

void hud_notice_first(void *record, std::uint32_t ticks, std::uint32_t texture, float *motion) noexcept
{
    store_u32(record, 0, 2);
    store_u32(record, 8, 0x42933333u);
    store_u32(record, 12, 0x3f7ae148u);
    const double travel = double(ticks) * hud_notice_speed; // FILD of the zero-extended ticks
    store_u32(record, 24, 0);
    store_u32(record, 28, 0);
    store_u32(record, 32, 0x44250000u);
    store_u32(record, 36, 0x43c00000u);
    store_u32(record, 16, 0x43040000u);
    store_u32(record, 20, 0x4299999au);
    *motion = round_f32(travel); // 449A8D FST: the subtraction uses the unrounded value
    const double x = travel - hud_notice_offset;
    notice_tail(record, texture);
    store_f32(record, 4, x);
}

void hud_notice_second(void *record, const float *motion, std::uint32_t texture) noexcept
{
    const double x = hud_notice_second_x - double(*motion); // 449AC1 reloads the binary32 motion
    store_u32(record, 0, 2);
    store_u32(record, 8, 0x43166666u);
    store_u32(record, 12, 0x3f7ae148u);
    store_u32(record, 24, 0);
    store_u32(record, 28, 0x43c20000u);
    store_f32(record, 4, x);
    store_u32(record, 32, 0x44500000u);
    store_u32(record, 36, 0x44210000u);
    store_u32(record, 16, 0x43266667u);
    store_u32(record, 20, 0x424ccccdu);
    notice_tail(record, texture);
}

namespace
{
void finish_or_start(void *record, double y, std::uint32_t height, std::uint32_t texture) noexcept
{
    store_u32(record, 0, 2);
    store_u32(record, 4, 0x43266666u);
    store_u32(record, 12, 0x3f7d70a4u);
    store_u32(record, 24, 0);
    store_u32(record, 28, 0);
    store_u32(record, 32, 0x44800000u);
    store_f32(record, 8, y);
    store_u32(record, 36, 0x44800000u);
    store_u32(record, 16, 0x4399999au);
    store_u32(record, 20, height);
    notice_tail(record, texture);
}
} // namespace

void hud_finish(void *record, const void *motion, std::uint32_t texture) noexcept
{
    finish_or_start(record, hud_finish_y - load_f32(motion, 0), 0x4399999au, texture);
}

void hud_start(void *record, const void *motion, std::uint32_t texture) noexcept
{
    finish_or_start(record, load_f32(motion, 0) + hud_start_y, 0x4319999au, texture);
}

std::uint32_t hud_wrong_y(const void *y) noexcept
{
    return bits_f32(round_f32(load_f32(y, 0) + hud_wrong_offset));
}

std::uint32_t hud_notice_y(std::uint32_t animation) noexcept
{
    return bits_f32(round_f32(hud_notice_base - double(animation))); // FSUBR
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_race_hud_draw.cpp declares, with the
// same parameter types.
namespace px = sgn::retail::portable_x87;
using sgn::retail::HudElementLayout;
using sgn::retail::RaceHudLayout;
using W = std::uint32_t;
extern "C" void sgn_hud_layout_x87(const float *value, const float *countdown, const HudElementLayout *input,
                                   HudElementLayout *output)
{
    px::hud_layout(value, countdown, input, output);
}
extern "C" W sgn_hud_displacement_x87(const float *displacement, RaceHudLayout *layouts, const unsigned *selected)
{
    return px::hud_displacement(displacement, layouts, selected);
}
extern "C" W sgn_hud_energy_ratio_x87(const sgn::retail::detail::SourceHudEnergyRatioArguments *arguments)
{
    return px::hud_energy_ratio(arguments);
}
extern "C" W sgn_hud_energy_phase_x87(const float *energy)
{
    return px::hud_energy_phase(energy);
}
extern "C" W sgn_hud_energy_volume_x87(const float *energy, const float *previous)
{
    return px::hud_energy_volume(energy, previous);
}
extern "C" void sgn_hud_energy_draw_x87(W *record, const float *ratio, const HudElementLayout *element0)
{
    px::hud_energy_draw(record, ratio, element0);
}
extern "C" void sgn_hud_notice_first_x87(W *record, W ticks, W texture, float *motion)
{
    px::hud_notice_first(record, ticks, texture, motion);
}
extern "C" void sgn_hud_notice_second_x87(W *record, const float *motion, W texture)
{
    px::hud_notice_second(record, motion, texture);
}
extern "C" void sgn_hud_finish_x87(W *record, const W *motion, W texture)
{
    px::hud_finish(record, motion, texture);
}
extern "C" void sgn_hud_start_x87(W *record, const W *motion, W texture)
{
    px::hud_start(record, motion, texture);
}
extern "C" W sgn_hud_wrong_y_x87(const W *y)
{
    return px::hud_wrong_y(y);
}
extern "C" W sgn_hud_notice_y_x87(W animation)
{
    return px::hud_notice_y(animation);
}
#endif
