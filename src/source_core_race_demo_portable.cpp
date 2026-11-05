#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_core_race_demo_x64.asm (40DDEA..40DE2F).
namespace sgn::retail::portable_x87
{
void demo_motion_40ddea(float *velocity, float *offset) noexcept
{
    *velocity = round_f32(double(*velocity) - double(std::bit_cast<float>(0x3eb33333u)));
    const double sum = double(*offset) + double(*velocity); // reloads the stored velocity
    *offset = round_f32(sum);                               // FST: the comparison uses the unrounded sum
    if (!(sum >= 0.0))                                      // C0: < and unordered
    {
        const std::uint32_t zero = 0, five = 0x40a00000u;
        std::memcpy(offset, &zero, sizeof zero);
        std::memcpy(velocity, &five, sizeof five);
    }
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_demo_motion_40ddea(float *velocity, float *offset)
{
    sgn::retail::portable_x87::demo_motion_40ddea(velocity, offset);
}
#endif
