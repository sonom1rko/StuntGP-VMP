#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_gameplay_scale_portable.cpp against
// src/source_gameplay_scale_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_gameplay_multiply_store_x87(const std::uint64_t *, const std::uint32_t *, float *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
using namespace sgn::test::x87;
// binary64 operands: every family widened, plus raw binary64 patterns (finite, subnormal,
// out of binary32 range, NaN) and values one half binary32 ulp off.
std::uint64_t binary64(Inputs &in, Family family) {
    const auto r = in.next();
    switch (r % 4) {
    case 0: return std::bit_cast<std::uint64_t>(double(in.draw(family)));
    case 1: return in.next();
    case 2: { const float f = in.draw(family); return std::bit_cast<std::uint64_t>(double(f)) + 0x0000000010000000ull - (r >> 8) % 3; }
    default: return std::bit_cast<std::uint64_t>(double(in.draw(family)) * 0x1p100 * ((r >> 8) % 2 ? 1.0 : 0x1p-250));
    }
}
int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_gameplay_scale_portable_tests <src/source_gameplay_scale_x64.asm>");
    const auto gameplay = AsmProcedure::load(argv[1], "sgn_source_gameplay_multiply_store_x87");
    Inputs in{0x445773445779ull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000; ++n) {
            const auto value = binary64(in, family);
            const auto scale = std::bit_cast<std::uint32_t>(in.draw(family));
            std::array<float, 1> g_ours{in.draw(Family::finite_bits)}, g_reference = g_ours;
            sgn::retail::portable_x87::gameplay_multiply_store(&value, &scale, g_ours.data());
            gameplay.run(address(&value), address(&scale), address(g_reference.data()));
            tally.compare_all_float(g_reference, g_ours, "gameplay 445773");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 1> g_real{};
            sgn_source_gameplay_multiply_store_x87(&value, &scale, g_real.data());
            sgn::retail::portable_x87::gameplay_multiply_store(&value, &scale, g_ours.data());
            tally.compare_all_float(g_real, g_ours, "gameplay native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
