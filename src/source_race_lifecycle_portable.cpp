#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_lifecycle_x64.asm (14 leaves).
// Comparisons follow FCOM/FNSTSW: "TEST AH,1" sees C0 (< and unordered), "TEST AH,41h" C0|C3
// (<, = and unordered), "TEST AH,40h" C3 (= and unordered).
namespace sgn::retail::portable_x87
{
namespace
{
double k(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
std::uint32_t ftol_low(double value) noexcept // 462860 chop, low DWORD (integer indefinite: 0)
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
bool c0(double a, double b) noexcept // C0 after comparing a with b
{
    return !(a >= b);
}
void put(void *p, std::size_t offset, std::uint32_t v) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(p) + offset, &v, sizeof v);
}
} // namespace
float lifecycle_i32_float(std::uint32_t value) noexcept
{
    return round_f32(double(static_cast<std::int32_t>(value)));
}
std::uint32_t lifecycle_float_low(const float *value) noexcept
{
    return ftol_low(double(*value));
}
std::uint32_t lifecycle_rolling(const float *a, const float *b) noexcept
{
    const double share = double(*a) * double(*b) * k(0x3c23d70au);
    const double margin = double(*a) - k(0x46ea6000u);
    return c0(margin, share) ? 1u : 0u; // FCOMPP: ST(0) margin against ST(1) share; SHR 8, AND 1
}
void lifecycle_finish_speed(const float *speed, std::uint32_t *out) noexcept
{
    out[0] = bits_f32(round_f32(std::fabs(double(*speed))));
    out[1] = 0; // adjacent field cleared between the stores
    const double v = std::bit_cast<float>(out[0]);
    if (c0(v, k(0x42055555u)))
        out[0] = 0x42055555u;
    else if (v > k(0x42c80000u))
        out[0] = 0x42c80000u;
}
std::uint32_t lifecycle_settle(std::uint32_t *r) noexcept
{
    if (c0(std::fabs(load_f32(r, 8)), k(0x3e800000u)) && c0(std::fabs(load_f32(r, 4)), k(0x3e800000u)) &&
        c0(std::fabs(load_f32(r, 0)), k(0x3f800000u)))
    {
        r[2] = 0, r[1] = 0, r[0] = 0;
        return 1;
    }
    const double acceleration = load_f32(r, 0) * k(0xbc23d70au);
    store_f32(r, 8, acceleration);                                      // FST
    const double velocity = (acceleration + load_f32(r, 4)) * k(0x3f733333u);
    store_f32(r, 4, velocity);                                          // FST
    store_f32(r, 0, velocity + load_f32(r, 0));
    return 0;
}
std::uint32_t lifecycle_spinner(std::uint32_t *r) noexcept
{
    std::uint32_t sound = 0, settled = 0;
    const double angle = load_f32(r, 4) * k(0x3f000000u) + load_f32(r, 0);
    const bool below_turn = c0(angle, k(0x43b40000u)); // FCOM before the FST
    store_f32(r, 0, angle);
    if (!below_turn)
    {
        store_f32(r, 0, angle - k(0x43b40000u)); // the unrounded angle
        sound = 46;
    }
    const double speed = load_f32(r, 4) * k(0x3f7ae148u);
    store_f32(r, 4, speed); // FST: the comparison keeps the unrounded speed
    if (c0(speed, k(0x40800000u)))
        r[1] = 0x40800000u;
    if (!(load_f32(r, 4) > k(0x40800000u)) && !(load_f32(r, 0) > k(0x41200000u)))
    {
        if (r[2] == 0)
        {
            r[2] = 1;
            sound = 50;
        }
        r[0] = 0;
        r[1] = 0;
        settled = 0x100;
    }
    return sound | settled;
}
void score_factory_add(float *score, std::uint32_t points) noexcept
{
    *score = round_f32(double(points) + double(*score)); // FILD QWORD of the zero-extended DWORD
}
void score_factory_layout(void *r, std::uint32_t mode) noexcept
{
    const float half_width = round_f32(load_f32(r, 0xbc) * k(0x3f000000u)); // [RSP]
    const double half_height = load_f32(r, 0xc0) * k(0x3f000000u);
    const double width = mode <= 2 ? load_f32(r, 0xbc) : double(half_width);
    store_f32(r, 0xe4, width);
    store_f32(r, 0xe8, half_height);
    store_f32(r, 0xb0, k(0x43a00000u) - width);
    store_f32(r, 0xb4, k(0x43700000u) - half_height);
}
void lifecycle_results_hud(float *value, std::uint32_t *active, const std::uint32_t *phase) noexcept
{
    if (*active == 0)
        return;
    const double v = *value, p = std::bit_cast<float>(*phase);
    bool reached;
    if (c0(v, p)) // rising towards the phase
    {
        double step = (k(0x42c80000u) - (p - v)) * k(0x3d800000u);
        if (c0(step, k(0x3dcccccdu)))
            step = k(0x3dcccccdu);
        const double next = step + v;
        *value = round_f32(next);
        reached = !c0(next, p) && next != p; // TEST AH,41h: only ordered > reaches the end
    }
    else
    {
        double step = (v - p) * k(0x3d800000u);
        if (c0(step, k(0x3dcccccdu)))
            step = k(0x3dcccccdu);
        const double next = v - step;
        *value = round_f32(next);
        reached = c0(next, p); // < and unordered
    }
    if (!reached)
        return;
    const auto target = *phase;
    *active = 0;
    std::memcpy(value, &target, sizeof target);
}
void lifecycle_all_overlay_rate(double *rate, float *out) noexcept
{
    double x = *rate;
    if (c0(x, 1.0))
        x -= k(0x3d4ccccdu);
    *out = round_f32(x);
    *rate = x; // FSTP QWORD: exact
}
float trial_distance(std::uint32_t offset, const float *distance) noexcept
{
    return round_f32(double(*distance) - double(offset)); // FSUBR
}
std::uint32_t trial_quotient(std::uint32_t count, const float *a, const float *b, float *out) noexcept
{
    const double q = double(count) * double(*a) / double(*b);
    *out = round_f32(q); // FST: 462860 converts the unrounded value
    return ftol_low(q);
}
std::uint32_t trial_special_offset(std::uint32_t value, const float *f) noexcept
{
    const double ratio = double(*f) / double(value);  // FDIVR
    return ftol_low(k(0x459c4000u) / ratio);           // FDIVR 5000
}
void trial_normalize(float *v) noexcept
{
    const double x = v[0], y = v[1], z = v[2];
    const double length2 = x * x + y * y + z * z; // X is ST(0): squared first, as 44ED40
    if (length2 == 0.0 || std::isnan(length2))
    {
        put(v, 8, 0), put(v, 4, 0), put(v, 0, 0);
        return;
    }
    const double inverse = 1.0 / std::sqrt(length2);
    v[0] = round_f32(inverse * double(v[0]));
    v[1] = round_f32(inverse * double(v[1]));
    v[2] = round_f32(inverse * double(v[2]));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" float sgn_lifecycle_i32_float(std::uint32_t v) { return px::lifecycle_i32_float(v); }
extern "C" std::uint32_t sgn_lifecycle_float_low(const float *v) { return px::lifecycle_float_low(v); }
extern "C" std::uint32_t sgn_lifecycle_rolling(const float *a, const float *b) { return px::lifecycle_rolling(a, b); }
extern "C" void sgn_lifecycle_finish_speed(const float *s, std::uint32_t *o) { px::lifecycle_finish_speed(s, o); }
extern "C" std::uint32_t sgn_lifecycle_settle(std::uint32_t *r) { return px::lifecycle_settle(r); }
extern "C" std::uint32_t sgn_lifecycle_spinner(std::uint32_t *r) { return px::lifecycle_spinner(r); }
extern "C" void sgn_score_factory_add(float *s, std::uint32_t p) { px::score_factory_add(s, p); }
extern "C" void sgn_score_factory_layout(void *r, std::uint32_t m) { px::score_factory_layout(r, m); }
extern "C" void sgn_lifecycle_results_hud(float *v, std::uint32_t *a, const std::uint32_t *p) { px::lifecycle_results_hud(v, a, p); }
extern "C" void sgn_lifecycle_all_overlay_rate(double *r, float *o) { px::lifecycle_all_overlay_rate(r, o); }
extern "C" float sgn_trial_distance(std::uint32_t o, const float *d) { return px::trial_distance(o, d); }
extern "C" std::uint32_t sgn_trial_quotient(std::uint32_t c, const float *a, const float *b, float *o) { return px::trial_quotient(c, a, b, o); }
extern "C" std::uint32_t sgn_trial_special_offset(std::uint32_t v, const float *f) { return px::trial_special_offset(v, f); }
extern "C" void sgn_trial_normalize(float *v) { px::trial_normalize(v); }
#endif
