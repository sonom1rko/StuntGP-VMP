#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_model_strength_portable.cpp against
// src/source_model_strength_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_light_strength_42e3bd(void *, const std::uint32_t *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_model_strength_portable_tests <src/source_model_strength_x64.asm>");
    const auto strength = AsmProcedure::load(argv[1], "sgn_source_light_strength_42e3bd");
    Inputs in{0x42e3bd000001ull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000; ++n) {
            const float start = in.draw(family);
            const std::array<std::uint32_t, 2> factors{std::bit_cast<std::uint32_t>(in.draw(family)),
                                                       n % 4 ? std::bit_cast<std::uint32_t>(in.draw(family)) : 0x3b808081u};
            std::array<float, 1> ours{start}, reference{start};
            sgn::retail::portable_x87::light_strength_42e3bd(ours.data(), factors.data());
            strength.run(address(reference.data()), address(factors.data()));
            tally.compare_all_float(reference, ours, "light strength 42E3BD");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 1> real{start};
            sgn_source_light_strength_42e3bd(real.data(), factors.data());
            tally.compare_all_float(real, ours, "light strength native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
