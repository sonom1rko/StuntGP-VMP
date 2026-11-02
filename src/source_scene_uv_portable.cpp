#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_scene_uv_x64.asm (4310A0).
// The FPREM loop ends with the exact truncated remainder of |x| by 1, which is std::fmod (exact
// by IEEE 754). The caller admits finite coordinates only, as the assembly notes.
namespace sgn::retail::portable_x87
{
void uv_coordinate_4310a0(void *coordinate) noexcept
{
    const double low = std::bit_cast<double>(0x3f50624dd2f1a9fcull), high = std::bit_cast<double>(0x3feff7ced916872bull),
                 delta = std::bit_cast<double>(0x3f747ae147ae147bull);
    const double x = load_f32(coordinate, 0);
    const double magnitude = x < 0.0 ? -x : x; // C0 set (x < 0 or unordered) takes FCHS
    const double fraction = std::fmod(magnitude, 1.0);
    if (!(fraction > low)) // TEST AH,41h; JZ upper: only ordered > skips
        store_f32(coordinate, 0, load_f32(coordinate, 0) + delta);
    if (!(fraction < high)) // TEST AH,1; JNZ done: < and unordered skip
        store_f32(coordinate, 0, load_f32(coordinate, 0) - delta);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_uv_coordinate_4310a0(void *coordinate) noexcept
{
    sgn::retail::portable_x87::uv_coordinate_4310a0(coordinate);
}
#endif
