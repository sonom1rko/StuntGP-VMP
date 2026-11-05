#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_texture_motion_x64.asm
// (4258DE, 425904, 4259E3). Wrap tests: "TEST AH,41h; JNZ" keeps <, = and unordered (only > wraps
// down), "TEST AH,1; JZ" skips >= (< and unordered wrap up).
namespace sgn::retail::portable_x87
{
std::uint32_t uv_first_4258de(const std::uint32_t *word, const void *kind, float *out) noexcept
{
    const double v = double(std::bit_cast<float>(*word)) * double(std::bit_cast<float>(0x3d400000u));
    std::uint32_t k;
    std::memcpy(&k, kind, sizeof k); // EAX: the captured kind, returned
    *out = round_f32(v);
    return k;
}
void uv_record_425904(void *r, const float *source, std::uint32_t kind) noexcept
{
    if (kind == 2)
    {
        const double sum = load_f32(r, 0xc) + load_f32(r, 4);
        std::uint32_t raw;
        std::memcpy(&raw, source, sizeof raw);
        std::memcpy(static_cast<std::uint8_t *>(r) + 8, &raw, sizeof raw);
        const float u = round_f32(sum);
        store_f32(r, 4, double(u));
        if (double(u) > 1.0)
            store_f32(r, 4, double(u) - 1.0);
        return;
    }
    const float u = round_f32(load_f32(r, 4) + load_f32(r, 0xc));
    store_f32(r, 4, double(u));
    const float v = round_f32(load_f32(r, 0x10) + load_f32(r, 8));
    store_f32(r, 8, double(v));
    if (double(u) > 1.0)
        store_f32(r, 4, double(u) - 1.0);
    if (double(v) > 1.0)
        store_f32(r, 8, double(v) - 1.0);
    if (!(load_f32(r, 4) >= -1.0))
        store_f32(r, 4, load_f32(r, 4) + 1.0);
    if (!(load_f32(r, 8) >= -1.0))
        store_f32(r, 8, load_f32(r, 8) + 1.0);
}
void uv_sky_4259e3(float *r) noexcept
{
    store_f32(r, 0, load_f32(r, 8) + load_f32(r, 0));
    store_f32(r, 4, load_f32(r, 4) + load_f32(r, 0xc));
    if (load_f32(r, 0) > 1.0)
        store_f32(r, 0, load_f32(r, 0) - 1.0);
    if (load_f32(r, 4) > 1.0)
        store_f32(r, 4, load_f32(r, 4) - 1.0);
    if (!(load_f32(r, 0) >= -1.0))
        store_f32(r, 0, load_f32(r, 0) + 1.0);
    if (!(load_f32(r, 4) >= -1.0))
        store_f32(r, 4, load_f32(r, 4) + 1.0);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" std::uint32_t sgn_source_uv_first_4258de(const std::uint32_t *word, const void *kind, float *out) noexcept
{
    return px::uv_first_4258de(word, kind, out);
}
extern "C" void sgn_source_uv_record_425904(void *r, const float *source, std::uint32_t kind) noexcept
{
    px::uv_record_425904(r, source, kind);
}
extern "C" void sgn_source_uv_sky_4259e3(float *r) noexcept
{
    px::uv_sky_4259e3(r);
}
#endif
