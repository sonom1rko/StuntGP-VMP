#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_gameplay_scale_x64.asm
// (4631EC FLD, 445773 FMUL, 445779 FSTP).
namespace sgn::retail::portable_x87
{
void gameplay_multiply_store(const std::uint64_t *value, const std::uint32_t *scale, float *out) noexcept
{
    *out = round_f32(std::bit_cast<double>(*value) * double(std::bit_cast<float>(*scale)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_gameplay_multiply_store_x87(const std::uint64_t *value, const std::uint32_t *scale,
                                                       float *out) noexcept
{
    sgn::retail::portable_x87::gameplay_multiply_store(value, scale, out);
}
#endif
