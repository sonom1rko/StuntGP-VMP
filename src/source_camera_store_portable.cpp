#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_camera_store_x64.asm (4349A2).
namespace sgn::retail::portable_x87
{
void camera_store_4349a2(const std::uint64_t *value, float *out) noexcept
{
    *out = round_f32(std::bit_cast<double>(*value)); // FLD QWORD (exact), FSTP DWORD
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_camera_store_4349a2(const std::uint64_t *value, float *out)
{
    sgn::retail::portable_x87::camera_store_4349a2(value, out);
}
#endif
