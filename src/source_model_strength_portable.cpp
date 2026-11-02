#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_model_strength_x64.asm (42E3BD).
namespace sgn::retail::portable_x87
{
void light_strength_42e3bd(void *strength, const std::uint32_t *factors) noexcept
{
    store_f32(strength, 0, load_f32(strength, 0) * load_f32(factors, 0) * load_f32(factors, 4)); // no spill between
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_light_strength_42e3bd(void *strength, const std::uint32_t *factors) noexcept
{
    sgn::retail::portable_x87::light_strength_42e3bd(strength, factors);
}
#endif
