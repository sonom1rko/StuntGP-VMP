#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_world_submission_x64.asm (4333E9, 4335E8,
// 4337FC, 433DD3, 433B07). DWORD moves stay raw copies; the U/V sums are FLD/FADD/FSTP.
namespace sgn::retail::portable_x87
{
namespace
{
std::uint32_t get(const void *p, std::size_t offset) noexcept
{
    std::uint32_t v;
    std::memcpy(&v, static_cast<const std::uint8_t *>(p) + offset, sizeof v);
    return v;
}
void put(void *p, std::size_t offset, std::uint32_t v) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(p) + offset, &v, sizeof v);
}
void position(void *out, const void *vertex) noexcept
{
    put(out, 0, get(vertex, 0));
    put(out, 4, get(vertex, 4));
    const auto depth = get(vertex, 28);
    put(out, 8, depth);
    put(out, 12, depth);
}
std::uint32_t replicate_alpha(std::uint32_t colour) noexcept
{
    const auto a = colour >> 24;
    return ((a << 8 | a) << 8) | a;
}
} // namespace
void submit_sky_4333e9(void *out, const void *attribute, const void *vertex, const void *uv) noexcept
{
    position(out, vertex);
    store_f32(out, 24, load_f32(uv, 0) + load_f32(attribute, 0)); // sky: U first
    store_f32(out, 28, load_f32(attribute, 4) + load_f32(uv, 4));
    put(out, 16, 0xffffffffu);
    put(out, 20, 0);
}
void submit_opaque_4335e8(void *out, const void *attribute, const void *vertex, const void *uv) noexcept
{
    const double u = load_f32(attribute, 0); // 4335E8: loaded before the position stores
    position(out, vertex);
    store_f32(out, 24, u + load_f32(uv, 0));
    const double v = load_f32(attribute, 4) + load_f32(uv, 4);
    const auto colour = get(attribute, 12) | 0xff000000u;
    store_f32(out, 28, v);
    put(out, 16, colour);
    put(out, 20, 0);
}
void submit_specular_4337fc(void *out, const void *attribute, const void *vertex, const void *uv) noexcept
{
    const double u = load_f32(attribute, 0);
    position(out, vertex);
    store_f32(out, 24, u + load_f32(uv, 0));
    const double v = load_f32(attribute, 4) + load_f32(uv, 4);
    const auto colour = get(attribute, 12);
    store_f32(out, 28, v);
    put(out, 16, colour);
    put(out, 20, replicate_alpha(colour));
}
void submit_multi_433dd3(void *out, const void *attribute, const void *vertex) noexcept
{
    position(out, vertex);
    put(out, 24, get(attribute, 0));
    const auto v = get(attribute, 4), colour = get(attribute, 12);
    put(out, 28, v);
    const auto u2 = get(vertex, 20), v2 = get(vertex, 24);
    put(out, 32, u2);
    put(out, 36, v2);
    put(out, 16, colour);
    put(out, 20, replicate_alpha(colour));
}
void submit_alpha_433b07(void *out, const void *attribute, const void *vertex, const void *uv, std::uint32_t mode,
                         std::uint32_t header_alpha) noexcept
{
    const double u = load_f32(attribute, 0);
    position(out, vertex);
    store_f32(out, 24, u + load_f32(uv, 0));
    store_f32(out, 28, load_f32(attribute, 4) + load_f32(uv, 4));
    put(out, 20, 0);
    if (mode == 0x50)
        put(out, 16, get(attribute, 12));
    else
        put(out, 16, (get(attribute, 12) & 0x00ffffffu) | header_alpha);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_source_submit_sky_4333e9(void *out, const void *a, const void *v, const void *uv) noexcept
{
    px::submit_sky_4333e9(out, a, v, uv);
}
extern "C" void sgn_source_submit_opaque_4335e8(void *out, const void *a, const void *v, const void *uv) noexcept
{
    px::submit_opaque_4335e8(out, a, v, uv);
}
extern "C" void sgn_source_submit_specular_4337fc(void *out, const void *a, const void *v, const void *uv) noexcept
{
    px::submit_specular_4337fc(out, a, v, uv);
}
extern "C" void sgn_source_submit_multi_433dd3(void *out, const void *a, const void *v) noexcept
{
    px::submit_multi_433dd3(out, a, v);
}
extern "C" void sgn_source_submit_alpha_433b07(void *out, const void *a, const void *v, const void *uv, std::uint32_t mode,
                                               std::uint32_t header_alpha) noexcept
{
    px::submit_alpha_433b07(out, a, v, uv, mode, header_alpha);
}
#endif
