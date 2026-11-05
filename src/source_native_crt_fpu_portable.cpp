#include "sgn/source_leaves_portable.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_native_crt_fpu_x64.asm.
namespace sgn::retail::portable_x87
{
std::uint32_t crt_probe_464188() noexcept
{
    // The CRT Pentium FDIV probe: n - (n / d) * d under PC53, spilled as binary64 and compared
    // with 0 (TEST AH,41h; SETZ: 1 for an ordered positive remainder).
    const double n = std::bit_cast<double>(0x4150017ec0000000ull), d = std::bit_cast<double>(0x4147ffff80000000ull);
    const double quotient = n / d, product = quotient * d, remainder = n - product;
    return remainder > 0.0 ? 1u : 0u;
}
void crt_precision_464176() noexcept
{
    // FNSTCW, PC := 53 bits, FLDCW, FNCLEX. Without an x87 unit every binary64 operation already
    // has 53-bit precision (the premise) and there are no x87 exception flags to clear.
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t sgn_crt_probe_464188()
{
    return sgn::retail::portable_x87::crt_probe_464188();
}
extern "C" void sgn_crt_precision_464176()
{
    sgn::retail::portable_x87::crt_precision_464176();
}
#endif
