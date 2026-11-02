#include "sgn/source_vehicle_draw_presentation_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <initializer_list>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_vehicle_draw_presentation_x64.asm,
// in instruction order. Register values are binary64 (53-bit precision control); comparisons
// follow the FCOM/FNSTSW tests ("TEST AH,40h" sees C3 for = and unordered, "TEST AH,1" C0 for <
// and unordered, "TEST AH,41h; JNZ" is taken for <, = and unordered).
namespace sgn::retail::portable_x87
{
namespace
{
const double vdp_zero = std::bit_cast<float>(0x00000000u);
const double vdp_one = std::bit_cast<float>(0x3f800000u);
const double vdp_speed_offset = std::bit_cast<float>(0x42855555u);
const double vdp_speed_scale = std::bit_cast<float>(0x3cc49ba6u);
const double vdp_launch_scale = std::bit_cast<float>(0x3b808081u);
const double vdp_distance_scale = std::bit_cast<float>(0x332bcc77u);
const double vdp_height = std::bit_cast<float>(0x428c0000u); // 70
const double vdp_glow_scale = std::bit_cast<float>(0x3983126fu);
const double vdp_glow_bias = std::bit_cast<float>(0x3dcccccdu);
const double vdp_hundredth = std::bit_cast<float>(0x3c23d70au);
const double vdp_glow_alpha = std::bit_cast<float>(0x43400000u); // 192
const double vdp_steering_scale = std::bit_cast<float>(0x41b60b61u);
// The control word the ftol sites save (PC53, RC nearest, all masked: the premise).
constexpr std::uint32_t vdp_control = 0x027fu;

void store_u32(void *base, std::size_t offset, std::uint32_t value) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
std::uint32_t load_u32(const void *base, std::size_t offset) noexcept
{
    std::uint32_t value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
// FLD/FSTP DWORD round trip: exact, a signalling NaN comes out quiet.
float pass_f32(const void *base, std::size_t offset) noexcept
{
    return round_f32(load_f32(base, offset));
}
// 462860 under a chop control word: FISTP QWORD, low DWORD; NaN and out of range store the
// integer indefinite 0x8000000000000000 (low DWORD 0).
std::uint32_t ftol_low(double value) noexcept
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
// (z*z + y*y) + x*x: 4153DF/415535 push the X, Y, Z differences, so Z is ST(0) and is squared first.
double squares(double x, double y, double z) noexcept
{
    return z * z + y * y + x * x;
}
} // namespace

void vdp_normalize_44ed40(void *v) noexcept
{
    // 44ED40 loads Z, Y, X: X is ST(0) and is squared first.
    const double length2 = squares(load_f32(v, 8), load_f32(v, 4), load_f32(v, 0));
    if (length2 == vdp_zero || std::isnan(length2)) // C3: = and unordered
    {
        store_u32(v, 8, 0);
        store_u32(v, 4, 0);
        store_u32(v, 0, 0);
        return;
    }
    const double inverse = vdp_one / std::sqrt(length2); // FSQRT, FDIVR 1
    store_f32(v, 0, inverse * load_f32(v, 0));
    store_f32(v, 4, inverse * load_f32(v, 4));
    store_f32(v, 8, inverse * load_f32(v, 8));
}

void vdp_steering_44f800(void *m, std::uint32_t steering, const std::uint32_t *trig) noexcept
{
    const auto index = ftol_low(double(std::bit_cast<float>(steering)) * vdp_steering_scale) & 0x1fffu;
    const float cosine = pass_f32(trig, 4 * std::size_t(index) + 8192);
    const float sine = pass_f32(trig, 4 * std::size_t(index));
    const float negative = round_f32(-double(sine)); // FCHS
    store_u32(m, 0, bits_f32(cosine));
    store_u32(m, 4, 0);
    store_u32(m, 8, bits_f32(negative));
    store_u32(m, 12, 0);
    store_u32(m, 16, 0);
    store_u32(m, 20, 0x3f800000u);
    store_u32(m, 24, 0);
    store_u32(m, 28, 0);
    store_u32(m, 32, bits_f32(sine));
    store_u32(m, 36, 0);
    store_u32(m, 40, bits_f32(cosine));
    for (const std::size_t offset : {44u, 48u, 52u, 56u})
        store_u32(m, offset, 0);
    store_u32(m, 60, 0x3f800000u);
}

void vdp_multiply_44efd0(void *out, const void *rotation, const void *s) noexcept
{
    auto *d = static_cast<std::uint8_t *>(out);
    const auto *r = static_cast<const std::uint8_t *>(rotation);
    for (unsigned column = 0; column < 3; ++column, d += 16, r += 16) // W stays untouched
    {
        store_f32(d, 0, load_f32(s, 32) * load_f32(r, 8) + load_f32(r, 4) * load_f32(s, 16) + load_f32(s, 0) * load_f32(r, 0));
        store_f32(d, 4, load_f32(r, 4) * load_f32(s, 20) + load_f32(s, 4) * load_f32(r, 0) + load_f32(r, 8) * load_f32(s, 36));
        store_f32(d, 8, load_f32(r, 4) * load_f32(s, 24) + load_f32(s, 8) * load_f32(r, 0) + load_f32(r, 8) * load_f32(s, 40));
    }
}

void vdp_cross_413b60(void *out, const void *in) noexcept
{
    store_f32(out, 0, load_f32(in, 4) * load_f32(in, 24) - load_f32(in, 8) * load_f32(in, 20));
    store_f32(out, 4, load_f32(in, 8) * load_f32(in, 16) - load_f32(in, 24) * load_f32(in, 0));
    store_f32(out, 8, load_f32(in, 20) * load_f32(in, 0) - load_f32(in, 4) * load_f32(in, 16));
    // The second row reads the binary32 results just stored.
    store_f32(out, 16, load_f32(out, 4) * load_f32(in, 8) - load_f32(out, 8) * load_f32(in, 4));
    store_f32(out, 20, load_f32(out, 8) * load_f32(in, 0) - load_f32(out, 0) * load_f32(in, 8));
    store_f32(out, 24, load_f32(out, 0) * load_f32(in, 4) - load_f32(out, 4) * load_f32(in, 0));
}

void vdp_segment_start(void *out, const void *const *inputs) noexcept
{
    const void *v = inputs[0], *m = inputs[1], *heave = inputs[2];
    const double x = load_f32(m, 32) * load_f32(v, 8) + load_f32(m, 16) * load_f32(v, 4) + load_f32(m, 0) * load_f32(v, 0);
    store_f32(out, 4, load_f32(m, 36) * load_f32(v, 8) + load_f32(m, 20) * load_f32(v, 4) + load_f32(m, 4) * load_f32(v, 0));
    store_f32(out, 8, load_f32(m, 40) * load_f32(v, 8) + load_f32(m, 24) * load_f32(v, 4) + load_f32(m, 8) * load_f32(v, 0));
    store_f32(out, 0, x);
    store_f32(out, 4, load_f32(out, 4) + load_f32(heave, 0));
}

void vdp_segment_step(void *out, const void *const *inputs) noexcept
{
    const void *d = inputs[0], *m = inputs[1], *extent = inputs[2];
    store_f32(out, 16, load_f32(m, 32) * load_f32(d, 8) + load_f32(m, 16) * load_f32(d, 4) + load_f32(m, 0) * load_f32(d, 0));
    store_f32(out, 20, load_f32(m, 36) * load_f32(d, 8) + load_f32(m, 20) * load_f32(d, 4) + load_f32(m, 4) * load_f32(d, 0));
    store_f32(out, 24, load_f32(m, 40) * load_f32(d, 8) + load_f32(m, 24) * load_f32(d, 4) + load_f32(m, 8) * load_f32(d, 0));
    const double step_x = load_f32(extent, 0) * load_f32(out, 16); // stays on the stack
    store_f32(out, 36, load_f32(extent, 0) * load_f32(out, 20));
    const double step_z = load_f32(extent, 0) * load_f32(out, 24);
    store_u32(out, 28, load_u32(d, 12)); // direction W, between the product and its store
    store_f32(out, 40, step_z);
    store_f32(out, 0, load_f32(out, 0) + step_x);
    store_f32(out, 4, load_f32(out, 4) + load_f32(out, 36));
    store_f32(out, 8, load_f32(out, 8) + load_f32(out, 40));
}

void vdp_segment_world(void *out, const void *const *inputs) noexcept
{
    const void *l = inputs[0], *bx = inputs[1], *up = inputs[2], *bz = inputs[3], *position = inputs[4];
    // FCHS, FMUL: compilers may fold (-a)*b into -(a*b) (FNMUL on arm64), identical for every
    // non-NaN value; only the sign of a NaN can differ (decision B, docs/PORTING-STATUS.md).
    const double across_x = -load_f32(l, 0) * load_f32(bx, 0); // stays on the stack
    const double negative = -load_f32(l, 0);
    float across_y = round_f32(negative * load_f32(bx, 4)); // [RSP+48]
    float across_z = round_f32(negative * load_f32(bx, 8)); // [RSP+52]
    const double height = vdp_height - load_f32(l, 4);
    const float lift_x = round_f32(height * load_f32(up, 0));
    const float lift_y = round_f32(height * load_f32(up, 4));
    const float lift_z = round_f32(height * load_f32(up, 8));
    const float along_x = round_f32(load_f32(l, 8) * load_f32(bz, 0));
    const float along_y = round_f32(load_f32(l, 8) * load_f32(bz, 4));
    const float along_z = round_f32(load_f32(l, 8) * load_f32(bz, 8));
    const double sum_x = across_x + double(lift_x);
    across_y = round_f32(double(across_y) + double(lift_y));
    across_z = round_f32(double(across_z) + double(lift_z));
    const double offset_x = sum_x + double(along_x);
    across_y = round_f32(double(along_y) + double(across_y));
    across_z = round_f32(double(along_z) + double(across_z));
    store_f32(out, 0, load_f32(position, 0) - offset_x);
    store_f32(out, 4, load_f32(position, 4) - double(across_y));
    store_f32(out, 8, load_f32(position, 8) - double(across_z));
}

void vdp_anchor(void *out, const void *const *inputs) noexcept
{
    const void *v = inputs[0], *m = inputs[1], *heave = inputs[2];
    const double y = load_f32(v, 4) + load_f32(heave, 0); // ST(2) of the three rows
    store_f32(out, 0, load_f32(m, 32) * load_f32(v, 8) + load_f32(m, 0) * load_f32(v, 0) + load_f32(m, 16) * y);
    store_f32(out, 4, load_f32(m, 36) * load_f32(v, 8) + load_f32(m, 4) * load_f32(v, 0) + load_f32(m, 20) * y);
    store_f32(out, 8, load_f32(m, 40) * load_f32(v, 8) + load_f32(m, 8) * load_f32(v, 0) + load_f32(m, 24) * y);
}

void vdp_project_415190(void *out, const void *const *inputs) noexcept
{
    const void *a = inputs[0], *m = inputs[1], *bx = inputs[2], *up = inputs[3], *bz = inputs[4];
    const void *position = inputs[5], *heave = inputs[6];
    const double x = load_f32(a, 4) * load_f32(m, 16) + load_f32(a, 8) * load_f32(m, 32) + load_f32(m, 0) * load_f32(a, 0);
    const float y = round_f32(load_f32(a, 4) * load_f32(m, 20) + load_f32(a, 8) * load_f32(m, 36) + load_f32(m, 4) * load_f32(a, 0));
    const float z = round_f32(load_f32(a, 4) * load_f32(m, 24) + load_f32(a, 8) * load_f32(m, 40) + load_f32(m, 8) * load_f32(a, 0));
    const double negative = -x; // FCHS
    float sum_x = round_f32(negative * load_f32(bx, 0)); // [RSP+64]
    float sum_y = round_f32(negative * load_f32(bx, 4)); // [RSP+68]
    const double across_z = negative * load_f32(bx, 8);
    const double height = vdp_height - double(y) - load_f32(heave, 0);
    const float lift_x = round_f32(height * load_f32(up, 0));
    const float lift_y = round_f32(height * load_f32(up, 4));
    const double lift_z = height * load_f32(up, 8);
    const float along_x = round_f32(double(z) * load_f32(bz, 0));
    const float along_y = round_f32(double(z) * load_f32(bz, 4));
    const float along_z = round_f32(double(z) * load_f32(bz, 8));
    sum_x = round_f32(double(lift_x) + double(sum_x));
    sum_y = round_f32(double(lift_y) + double(sum_y));
    const double partial_z = across_z + lift_z; // FADDP ST(1),ST(0)
    sum_x = round_f32(double(along_x) + double(sum_x));
    sum_y = round_f32(double(along_y) + double(sum_y));
    const double sum_z = partial_z + double(along_z);
    store_f32(out, 0, load_f32(position, 0) - double(sum_x));
    store_f32(out, 4, load_f32(position, 4) - double(sum_y));
    store_f32(out, 8, load_f32(position, 8) - sum_z);
}

std::uint32_t vdp_speed_alpha(const void *speed, void *alpha) noexcept
{
    const double excess = load_f32(speed, 0) - vdp_speed_offset;
    if (!(excess >= vdp_zero)) // C0: < and unordered
        return 0;
    const double value = excess * vdp_speed_scale;
    store_f32(alpha, 0, value); // FST: the comparison uses the unrounded value
    if (value > vdp_one)
        store_u32(alpha, 0, 0x3f800000u);
    return 1;
}

std::uint32_t vdp_launch_alpha(const void *level) noexcept
{
    std::int32_t value;
    std::memcpy(&value, level, sizeof value);
    return bits_f32(round_f32(double(value) * vdp_launch_scale)); // FILD DWORD
}

std::uint32_t vdp_distance_alpha(const void *a, const void *b) noexcept
{
    const double x = load_f32(a, 0) - load_f32(b, 0), y = load_f32(a, 4) - load_f32(b, 4),
                 z = load_f32(a, 8) - load_f32(b, 8);
    const float t = round_f32(squares(x, y, z) * vdp_distance_scale);
    if (!(double(t) >= vdp_zero)) // C0: < and unordered
        return 0;
    if (double(t) > vdp_one)
        return 0x3f800000u;
    return bits_f32(t);
}

std::uint32_t vdp_glow(void *sprite, const void *const *inputs) noexcept
{
    const void *a = inputs[0], *b = inputs[1];
    const double x = load_f32(a, 0) - load_f32(b, 0), y = load_f32(a, 4) - load_f32(b, 4),
                 z = load_f32(a, 8) - load_f32(b, 8);
    double glow = std::sqrt(squares(x, y, z)) * vdp_glow_scale + vdp_glow_bias;
    if (glow > vdp_one) // TEST AH,41h; JNZ unclamped: <, = and unordered keep it
        glow = vdp_one;
    const auto first = *static_cast<const std::uint32_t *>(inputs[2]);
    const auto second = (0u - *static_cast<const std::uint32_t *>(inputs[3])) & 0x1fffu;
    const void *trig = inputs[4];
    const double pulse = load_f32(trig, 4 * std::size_t(first)) * vdp_hundredth + (glow + glow); // FADDP: table term first
    const auto alpha = ftol_low(glow * vdp_glow_alpha);
    const auto alpha16 = static_cast<std::uint16_t>(alpha);
    std::memcpy(static_cast<std::uint8_t *>(sprite) + 6, &alpha16, sizeof alpha16);
    const float cosine = pass_f32(trig, 4 * std::size_t(second) + 8192);
    store_u32(sprite, 80, 0);
    store_u32(sprite, 72, bits_f32(cosine));
    store_u32(sprite, 76, bits_f32(pass_f32(trig, 4 * std::size_t(second))));
    store_f32(sprite, 40, pulse);
    store_f32(sprite, 44, pulse);
    store_f32(sprite, 48, pulse);
    return vdp_control << 16 | (vdp_control | 0x0c00u); // oldCW:truncCW left by the ftol
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_vehicle_draw_presentation.cpp declares.
namespace px = sgn::retail::portable_x87;
extern "C"
{
    void sgn_vdp_normalize_44ed40(void *v) noexcept
    {
        px::vdp_normalize_44ed40(v);
    }
    void sgn_vdp_steering_44f800(void *m, std::uint32_t steering, const std::uint32_t *trig) noexcept
    {
        px::vdp_steering_44f800(m, steering, trig);
    }
    void sgn_vdp_multiply_44efd0(void *out, const void *rotation, const void *steering) noexcept
    {
        px::vdp_multiply_44efd0(out, rotation, steering);
    }
    void sgn_vdp_cross_413b60(void *out, const void *in) noexcept
    {
        px::vdp_cross_413b60(out, in);
    }
    void sgn_vdp_segment_start(void *out, const void *const *inputs) noexcept
    {
        px::vdp_segment_start(out, inputs);
    }
    void sgn_vdp_segment_step(void *out, const void *const *inputs) noexcept
    {
        px::vdp_segment_step(out, inputs);
    }
    void sgn_vdp_segment_world(void *out, const void *const *inputs) noexcept
    {
        px::vdp_segment_world(out, inputs);
    }
    void sgn_vdp_anchor(void *out, const void *const *inputs) noexcept
    {
        px::vdp_anchor(out, inputs);
    }
    void sgn_vdp_project_415190(void *out, const void *const *inputs) noexcept
    {
        px::vdp_project_415190(out, inputs);
    }
    std::uint32_t sgn_vdp_speed_alpha(const void *speed, void *alpha) noexcept
    {
        return px::vdp_speed_alpha(speed, alpha);
    }
    std::uint32_t sgn_vdp_launch_alpha(const void *level) noexcept
    {
        return px::vdp_launch_alpha(level);
    }
    std::uint32_t sgn_vdp_distance_alpha(const void *a, const void *b) noexcept
    {
        return px::vdp_distance_alpha(a, b);
    }
    std::uint32_t sgn_vdp_glow(void *sprite, const void *const *inputs) noexcept
    {
        return px::vdp_glow(sprite, inputs);
    }
}
#endif
