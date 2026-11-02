#include "sgn/source_race_ring_render_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_ring_render_x64.asm, in
// instruction order. Register values are binary64 (53-bit precision control); comparisons follow
// the FCOMP/FNSTSW tests ("TEST AH,40h" sees C3 for = and unordered, "TEST AH,1" C0 for < and
// unordered, "TEST AH,41h; JZ" is taken for ordered >).
namespace sgn::retail::portable_x87
{
namespace
{
const double ring_zero = std::bit_cast<float>(0x00000000u);
const double ring_one = std::bit_cast<float>(0x3f800000u);
const double ring_hundred = std::bit_cast<float>(0x42c80000u);

// ring_ftol (462860 under a chop control word): FISTP QWORD, low DWORD; NaN and out of range
// store the integer indefinite 0x8000000000000000 (low DWORD 0).
std::uint32_t ftol_low(double value) noexcept
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
} // namespace

std::uint32_t ring_nonzero_41f313(const float *value) noexcept
{
    const double v = *value;
    return v == ring_zero || std::isnan(v) ? 0 : 1; // SETZ after TEST AH,40h
}

std::uint32_t ring_depth_41ee19(const void *point) noexcept
{
    if (!(load_f32(point, 8) >= ring_zero)) // C0: < and unordered reject
        return 0;
    if (load_f32(point, 8) > ring_one) // TEST AH,41h; JZ reject: ordered >
        return 0;
    return 1;
}

void ring_mul_float(const float *a, const float *b, float *out) noexcept
{
    *out = round_f32(double(*a) * double(*b));
}

void ring_mul_extended(const float *a, const float *b, void *out) noexcept
{
    store_f80(out, 0, double(*a) * double(*b)); // lossless transport of the retained value
}

std::uint32_t ring_mul_integer(const float *a, const float *b) noexcept
{
    return ftol_low(double(*a) * double(*b));
}

std::uint32_t ring_uint_alpha(const std::uint32_t *alpha, const float *opacity) noexcept
{
    return ftol_low(double(*alpha) * double(*opacity)); // 41F339: FILD of the zero-extended alpha
}

void ring_world_point_41e792(const SourceRingPointInputs *inputs, void *out) noexcept
{
    const void *s = inputs->shape, *m = inputs->matrix, *p = inputs->point;
    const double w = *inputs->width;
    const double a = w * load_f32(s, 0), b = w * load_f32(s, 4), c = w * load_f32(s, 8);
    const float x = round_f32(a * load_f32(m, 0x00) + c * load_f32(m, 0x20) + b * load_f32(m, 0x10)); // 41E7C5
    const float y = round_f32(c * load_f32(m, 0x24) + b * load_f32(m, 0x14) + a * load_f32(m, 0x04)); // 41E7E4
    const double z = a * load_f32(m, 0x08) + c * load_f32(m, 0x28) + b * load_f32(m, 0x18);
    store_f32(out, 0, double(x) + load_f32(p, 0));
    store_f32(out, 4, double(y) + load_f32(p, 4));
    store_f32(out, 8, z + load_f32(p, 8)); // the fourth word is not written
}

void ring_screen_head_41ee41(const SourceRingScreenInputs *inputs) noexcept
{
    const void *profile = inputs->profile, *point = inputs->point;
    auto *frame = static_cast<std::uint8_t *>(inputs->frame); // logical source EBP
    const double scale = *inputs->scale;
    const auto at = [frame](std::ptrdiff_t offset) { return frame + offset; };
    store_f32(at(-0x4), 0, scale * load_f32(profile, 0x100) * load_f32(point, 8) * ring_hundred); // 41EEB8
    const float half_y = round_f32(scale * load_f32(profile, 0x104) * load_f32(point, 8) * ring_hundred); // 41EF19
    const double left_x = load_f32(point, 0) - load_f32(at(-0x4), 0);
    store_f32(at(-0x104), 0, left_x); // 41EF21 FST: extended left X retained
    const double left_y = load_f32(point, 4) - double(half_y);
    store_f32(at(-0x100), 0, left_y);
    const double right_x = load_f32(at(-0x4), 0) + load_f32(point, 0);
    store_f32(at(-0x4), 0, right_x);
    store_f32(at(-0xe4), 0, right_x);
    std::uint32_t word;
    std::memcpy(&word, at(-0x4), sizeof word);
    store_f32(at(-0xe0), 0, left_y);
    const float right_y = round_f32(double(half_y) + load_f32(point, 4));
    std::memcpy(at(-0xc4), &word, sizeof word);
    store_f32(at(-0xc0), 0, right_y);
    store_f32(at(-0xa4), 0, left_x);
    std::memcpy(at(-0xa0), &right_y, sizeof right_y);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_race_ring_render.cpp declares, with the
// same parameter types.
namespace px = sgn::retail::portable_x87;
extern "C" std::uint32_t sgn_source_ring_nonzero_41f313(const float *value) noexcept
{
    return px::ring_nonzero_41f313(value);
}
extern "C" std::uint32_t sgn_source_ring_depth_41ee19(const void *point) noexcept
{
    return px::ring_depth_41ee19(point);
}
extern "C" void sgn_source_ring_mul_float(const float *a, const float *b, float *out) noexcept
{
    px::ring_mul_float(a, b, out);
}
extern "C" void sgn_source_ring_mul_extended(const float *a, const float *b, void *out) noexcept
{
    px::ring_mul_extended(a, b, out);
}
extern "C" std::uint32_t sgn_source_ring_mul_integer(const float *a, const float *b) noexcept
{
    return px::ring_mul_integer(a, b);
}
extern "C" std::uint32_t sgn_source_ring_uint_alpha(const std::uint32_t *alpha, const float *opacity) noexcept
{
    return px::ring_uint_alpha(alpha, opacity);
}
extern "C" void sgn_source_ring_world_point_41e792(const SourceRingPointInputs *inputs, void *out) noexcept
{
    px::ring_world_point_41e792(inputs, out);
}
extern "C" void sgn_source_ring_screen_head_41ee41(const SourceRingScreenInputs *inputs) noexcept
{
    px::ring_screen_head_41ee41(inputs);
}
#endif
