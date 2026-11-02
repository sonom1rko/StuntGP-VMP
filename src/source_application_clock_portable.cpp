#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_application_clock_x64.asm
// (44E649 FILD QWORD of the zero-extended milliseconds, 44E657 FMUL, 44E669 FSTP).
namespace sgn::retail::portable_x87
{
float application_frame_scale(std::uint32_t milliseconds) noexcept
{
    return round_f32(double(milliseconds) * double(std::bit_cast<float>(0x3d75c28fu)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" float source_application_frame_scale_x87(std::uint32_t milliseconds)
{
    return sgn::retail::portable_x87::application_frame_scale(milliseconds);
}
#endif
