#include "sgn/source_leaves_portable.hpp"
#include "sgn/vehicle_score.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_score_popup_update_x64.asm (40179A,
// 401A10, 401A93, 401064). The first three address the popup from +0x18, as the source ESI does;
// 401064 from its start. Integer arithmetic wraps at 32 bits; comparisons follow FCOM/FNSTSW
// ("TEST AH,1": < and unordered; "TEST AH,41h": <, = and unordered; "TEST AH,40h": = and unordered).
namespace sgn::retail::portable_x87
{
namespace
{
double k(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
struct Record
{
    std::uint8_t *base;
    double f(std::ptrdiff_t o) const noexcept { return load_f32(base, std::size_t(o)); }
    void set(std::ptrdiff_t o, double v) const noexcept { store_f32(base, std::size_t(o), v); }
    std::uint32_t w(std::ptrdiff_t o) const noexcept
    {
        std::uint32_t v;
        std::memcpy(&v, base + o, sizeof v);
        return v;
    }
    void put(std::ptrdiff_t o, std::uint32_t v) const noexcept { std::memcpy(base + o, &v, sizeof v); }
};
std::uint32_t ftol_low(double value) noexcept // 462860 chop, low DWORD (integer indefinite: 0)
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
bool c0(double a, double b) noexcept
{
    return !(a >= b);
}
// score_blend: per-channel colour mix with the 8-bit factor in EAX, 32-bit wrapping arithmetic.
std::uint32_t blend(std::uint32_t factor, std::uint32_t c, std::uint32_t d) noexcept
{
    std::uint32_t r9 = (c >> 16) & 0xffu, r11 = (d >> 16) & 0xffu;
    r11 = ((r11 - r9) * factor) & 0xffffff00u;
    r11 = (r11 + (r9 << 8)) << 8;
    std::uint32_t out = r11;
    r9 = (c >> 8) & 0xffu, r11 = (d >> 8) & 0xffu;
    r11 = ((r11 - r9) * factor) & 0xffffff00u;
    out |= r11 + (r9 << 8);
    const std::uint32_t lc = c & 0xffu, ld = d & 0xffu;
    const auto low = static_cast<std::uint32_t>(static_cast<std::int32_t>((ld - lc) * factor) >> 8) + lc; // SAR
    return out | low;
}
// One fade channel (flags 0x10 and 0x08): ramp in until "in", hold, ramp out over "out".
void fade(const Record &r, std::uint32_t t, std::ptrdiff_t value, std::ptrdiff_t in, std::ptrdiff_t out,
          std::ptrdiff_t target) noexcept
{
    if (c0(double(t), r.f(in)))
    {
        r.set(target, double(t) * r.f(value) / r.f(in));
        return;
    }
    const std::uint32_t total = r.w(0x14);
    const double end = double(total) - r.f(out);
    if (!(double(t) > end)) // TEST AH,41h; JNZ: <=, = and unordered hold the value
        r.set(target, r.f(value));
    else
        r.set(target, double(total - t) * r.f(value) / r.f(out));
}
} // namespace
void score_prefix_40179a(void *popup, const void *gravity) noexcept
{
    const Record r{static_cast<std::uint8_t *>(popup) + 0x18};
    r.set(0x98, r.f(0x98) + r.f(-4));
    r.set(0x9c, r.f(0x9c) + r.f(0));
    if (c0(r.f(0), k(0x4326aaabu)))
    {
        // score_gravity on the velocity at -4/0/+4 with the factor at +0xC.
        const double factor = std::bit_cast<float>(r.w(0x0c));
        const double v0 = r.f(-4), v1 = r.f(0), v2 = r.f(4);
        const double speed2 = v0 * v0 + v1 * v1 + v2 * v2; // v0 is ST(0): squared first
        if (!(speed2 > k(0x46d9038eu)))
        {
            const double gx = load_f32(gravity, 0) * factor;
            const float gy = round_f32(load_f32(gravity, 4) * factor);
            const float gz = round_f32(load_f32(gravity, 8) * factor);
            r.set(-4, gx + r.f(-4));
            r.set(0, double(gy) + r.f(0));
            r.set(4, double(gz) + r.f(4));
        }
    }
    const auto flags = r.base[-8];
    const std::uint32_t t = r.w(0x10);
    if (flags & 0x10)
        fade(r, t, 0x3c, 0x40, 0x44, 0x48);
    else
        r.put(0x48, r.w(0x3c));
    if (flags & 0x08)
        fade(r, t, 0x2c, 0x30, 0x34, 0x38);
    else
        r.put(0x38, r.w(0x2c));
    if (flags & 0x01)
    {
        double turn;
        if (c0(double(t), r.f(0x50)))
            turn = (r.f(0x50) - double(t)) * r.f(0x4c) / r.f(0x50);
        else
        {
            const double end = double(r.w(0x14)) - r.f(0x54);
            if (!(double(t) > end))
            {
                turn = 0.0;
                r.put(0x58, 0);
            }
            else
                turn = (double(t) - end) * r.f(0x4c) / r.f(0x54);
        }
        const float angle = round_f32(turn + r.f(0x58)); // FST [RSP+116], FSTP +58
        r.set(0x58, double(angle));
        if (!c0(double(angle), k(0x43b40000u)))
            r.set(0x58, double(angle) - k(0x43b40000u));
        else if (c0(double(angle), 0.0))
            r.set(0x58, double(angle) + k(0x43b40000u));
    }
    if (flags & 0x20)
    {
        if (c0(double(t), r.f(0x5c)))
            r.put(0xdc, blend(ftol_low(double(t * 255u) / r.f(0x5c)), r.w(0x64), r.w(0x68)));
        else
        {
            const std::uint32_t total = r.w(0x14);
            if (!(double(t) > double(total) - r.f(0x60)))
                r.put(0xdc, r.w(0x68));
            else
            {
                const std::uint32_t span = total * 255u - t * 255u;
                r.put(0xdc, blend(ftol_low(k(0x437f0000u) - double(span) / r.f(0x60)), r.w(0x68), r.w(0x6c)));
            }
        }
    }
    else
        r.put(0xdc, r.w(0x64));
}
std::uint32_t score_overlay_401a10(void *popup, float *xy) noexcept
{
    const Record r{static_cast<std::uint8_t *>(popup) + 0x18};
    if (r.w(0x80) != 1)
        return 0;
    const double t = r.w(0x10);
    if (c0(t, r.f(0x8c)))
        return 0;
    if (!c0(t, double(r.w(0x14)) - r.f(0x90)))
        return 0;
    const double timer = r.f(0x88) + r.f(0x84);
    r.set(0x84, timer); // FST: the comparison keeps the unrounded sum
    if (!(timer > k(0x42700000u)))
        return 0;
    r.put(0x84, 0);
    const auto y = r.w(0x9c);
    std::memcpy(&xy[1], &y, sizeof y);
    xy[0] = round_f32(r.f(0xcc) + r.f(0x98));
    return 1;
}
void score_tail_401a93(void *popup) noexcept
{
    const Record r{static_cast<std::uint8_t *>(popup) + 0x18};
    const std::uint32_t age = r.w(0x10) + 1u;
    r.put(0x10, age);
    if (!(age < r.w(0x14))) // JC: unsigned
        r.put(-0x18, 0);
    r.put(0xc4, ftol_low(r.f(0x48)));
    if (r.f(0x38) == 0.0 || std::isnan(r.f(0x38))) // C3: = and unordered
        r.put(0x38, 0x3dcccccdu);
    r.put(0xd4, r.w(0x38));
    r.put(0xd8, r.w(0x38));
    r.put(0xc8, r.w(0x58));
}
void score_sparkle_401064(void *popup, std::uint32_t *random, const float *xy) noexcept
{
    const Record r{static_cast<std::uint8_t *>(popup)};
    const auto draw = [&](double amplitude) {
        *random = *random * 0x343fdu + 0x269ec3u;
        const auto sample = static_cast<std::int32_t>((*random >> 16) & 0x7fffu) - 0x3fff;
        return double(sample) * amplitude * k(0x38000100u);
    };
    r.put(0xd4, 2);
    r.put(0xbc, 0x43800000u);
    r.put(0xc0, 0x43800000u);
    r.put(0x10, 0x18);
    r.put(0x2c, 0x1e);
    r.put(0x24, 0xbf000000u);
    r.set(0x14, draw(k(0x41700000u)));
    r.set(0x18, draw(k(0x40f00000u)) - k(0x40f00000u));
    for (const auto &[offset, value] : std::initializer_list<std::pair<std::ptrdiff_t, std::uint32_t>>{
             {0x70, 0}, {0x64, 0x41000000u}, {0x68, 0}, {0x6c, 0x41700000u}, {0x50, 0}, {0x44, 0x3dcccccdu},
             {0x48, 0x40c00000u}, {0x4c, 0x41700000u}, {0x54, 0x437f0000u}, {0x58, 0x41100000u}, {0x5c, 0x41700000u},
             {0x8c, 0xffffffffu}, {0x00, 1}, {0x08, 0}, {0x28, 0}, {0x40, 0}, {0x98, 0}, {0x34, 0}, {0xd8, 0x58}})
        r.put(offset, value);
    r.put(0xac, r.w(0x10));
    r.put(0xdc, 0);
    r.put(0xe0, 0);
    r.put(0xec, 0x3f800000u);
    r.put(0xf0, 0x3f800000u);
    r.set(0xe4, r.f(0xbc) * k(0x3f000000u));
    r.set(0xe8, r.f(0xc0) * k(0x3f000000u));
    r.set(0xb0, k(0x43a00000u) - r.f(0xe4));
    r.set(0xb4, k(0x43700000u) - r.f(0xe8));
    const double x = xy[0];
    r.put(0xb8, 0x3f800000u);
    r.set(0xb0, x - r.f(0xe4));
    r.set(0xb4, double(xy[1]) - r.f(0xe8));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
using sgn::retail::VehicleScorePopup;
extern "C" void sgn_source_score_prefix_40179a(VehicleScorePopup *p, const sgn::Vec3 *g) { px::score_prefix_40179a(p, g); }
extern "C" std::uint32_t sgn_source_score_overlay_401a10(VehicleScorePopup *p, float *xy) { return px::score_overlay_401a10(p, xy); }
extern "C" void sgn_source_score_tail_401a93(VehicleScorePopup *p) { px::score_tail_401a93(p); }
extern "C" void sgn_source_score_sparkle_401064(VehicleScorePopup *p, std::uint32_t *random, const float *xy)
{
    px::score_sparkle_401064(p, random, xy);
}
#endif
