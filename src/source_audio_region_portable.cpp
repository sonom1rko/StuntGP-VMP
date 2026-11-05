#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <array>
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_audio_region_x64.asm (4278A0..427B3F):
// the cross product, the transposed 4x4 basis, the camera point in region space, then six planes
// tested on the sign bit of their binary32 dot product (TEST r32; JL: negative, -0 and negative
// NaN included). The 0/+-1 plane coefficients are multiplied as the source does, so the signs of
// zeros match.
namespace sgn::retail::portable_x87
{
namespace
{
double k(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
bool negative(float v) noexcept
{
    return static_cast<std::int32_t>(bits_f32(v)) < 0;
}
// One plane: ((a * z) + (b * y)) + (c * x), stored as binary32. Not inlined: with constant coefficients
// an optimiser turns the multiplication by -1 into a sign flip, which also flips the sign of a NaN.
#if defined(__GNUC__)
[[gnu::noinline]]
#endif
float plane(std::uint32_t a, std::uint32_t b, std::uint32_t c, float x, float y, float z) noexcept
{
    return round_f32(k(a) * double(z) + k(b) * double(y) + k(c) * double(x));
}
} // namespace
std::uint32_t audio_contains_4278a0(const void *r, const void *camera) noexcept
{
    // 4278AF..4278EC: cross product of the two region axes at +32 and +48.
    const float c0 = round_f32(load_f32(r, 36) * load_f32(r, 56) - load_f32(r, 52) * load_f32(r, 40));
    const float c1 = round_f32(load_f32(r, 48) * load_f32(r, 40) - load_f32(r, 32) * load_f32(r, 56));
    const float c2 = round_f32(load_f32(r, 52) * load_f32(r, 32) - load_f32(r, 48) * load_f32(r, 36));
    // 4278EF/4278FD: rows (c, axis32, axis48, 0001), transposed. Column j of the transpose: T[4j..4j+3].
    const std::array<double, 16> t{double(c0), load_f32(r, 32), load_f32(r, 48), 0.0,
                                   double(c1), load_f32(r, 36), load_f32(r, 52), 0.0,
                                   double(c2), load_f32(r, 40), load_f32(r, 56), 0.0,
                                   0.0,        load_f32(r, 44), load_f32(r, 60), 1.0};
    const double dx = load_f32(camera, 0) - load_f32(r, 0), dy = load_f32(camera, 4) - load_f32(r, 4),
                 dz = load_f32(camera, 8) - load_f32(r, 8);
    const float lx = round_f32(t[8] * dz + t[4] * dy + t[0] * dx + t[12]);
    const float ly = round_f32(t[9] * dz + t[5] * dy + t[1] * dx + t[13]);
    const double lz = t[10] * dz + t[6] * dy + t[2] * dx + t[14]; // stays on the stack
    const float px = round_f32(double(lx) + load_f32(r, 0));
    const float py = round_f32(double(ly) + load_f32(r, 4));
    const float pz = round_f32(lz + load_f32(r, 8));
    // Corner offsets: X stays on the stack, Y/Z are spilled, each then added to the position.
    const auto corner = [&](std::uint32_t hx, std::uint32_t hy, std::uint32_t hz, float &ox, float &oy, float &oz) {
        const double ax = k(hx) * load_f32(r, 16) + load_f32(r, 0);
        const float sy = round_f32(round_f32(k(hy) * load_f32(r, 20)) + load_f32(r, 4));
        const float sz = round_f32(round_f32(k(hz) * load_f32(r, 24)) + load_f32(r, 8));
        ox = round_f32(double(px) - ax);
        oy = round_f32(double(py) - double(sy));
        oz = round_f32(double(pz) - double(sz));
    };
    float x, y, z;
    corner(0xbf000000u, 0x3f000000u, 0xbf000000u, x, y, z); // 427977
    if (!negative(plane(0x00000000u, 0x00000000u, 0xbf800000u, x, y, z)))
        return 0;
    if (!negative(plane(0x00000000u, 0x3f800000u, 0x00000000u, x, y, z)))
        return 0;
    if (!negative(plane(0xbf800000u, 0x00000000u, 0x00000000u, x, y, z)))
        return 0;
    corner(0x3f000000u, 0xbf000000u, 0x3f000000u, x, y, z); // 427A5B
    if (!negative(plane(0x00000000u, 0x00000000u, 0x3f800000u, x, y, z)))
        return 0;
    if (!negative(plane(0x00000000u, 0xbf800000u, 0x00000000u, x, y, z)))
        return 0;
    return negative(plane(0x3f800000u, 0x00000000u, 0x00000000u, x, y, z)) ? 1 : 0; // 427B39 SETL
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t sgn_source_audio_contains_4278a0(const void *region_position, const void *camera) noexcept
{
    return sgn::retail::portable_x87::audio_contains_4278a0(region_position, camera);
}
#endif
