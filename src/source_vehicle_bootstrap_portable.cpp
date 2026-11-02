#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_vehicle_bootstrap_x64.asm.
namespace sgn::retail::portable_x87
{
void bootstrap_maximum_z(float *value, const float *candidate) noexcept
{
    const double v = *value;
    *value = !(v >= double(*candidate)) ? round_f32(double(*candidate)) : round_f32(v); // C0: < and unordered
}
void bootstrap_negate_x(float *value) noexcept
{
    *value = round_f32(-double(*value)); // FCHS: sign only
}
void bootstrap_extent(const float *value, float *out) noexcept
{
    *out = round_f32(double(*value) * double(std::bit_cast<float>(0x3f7d70a4u)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_bootstrap_maximum_z(float *value, const float *candidate)
{
    px::bootstrap_maximum_z(value, candidate);
}
extern "C" void sgn_bootstrap_negate_x(float *value)
{
    px::bootstrap_negate_x(value);
}
extern "C" void sgn_bootstrap_extent(const float *value, float *out)
{
    px::bootstrap_extent(value, out);
}
#endif
