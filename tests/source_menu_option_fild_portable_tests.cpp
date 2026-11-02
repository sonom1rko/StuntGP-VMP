#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"


// NEW (porting macOS/Linux, Fase 2): differential test of src/source_menu_option_fild_portable.cpp against
// src/source_menu_option_fild_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_menu_option_fild_fstp(std::uint32_t) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_menu_option_fild_portable_tests <src/source_menu_option_fild_x64.asm>");
    auto procedure = AsmProcedure::load(argv[1], "sgn_menu_option_fild_fstp");

    Inputs in{0x3767472507ull};
    Tally tally;
    const auto words = [&](Family family, unsigned k) {
        // Integer operands: small signed values, wide ones and the limits; float operands drawn by family.
        const auto r = in.next();
        if (k == 0 || k == 99)
            return r % 4 == 0 ? static_cast<std::uint32_t>(r >> 32) : r % 4 == 1 ? ((r >> 3) % 2 ? 0x7fffffffu : 0x80000000u) : static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 64);
        return std::bit_cast<std::uint32_t>(in.draw(family));
    };
    for (const auto family : all_families)
        for (unsigned n = 0; n < 60000; ++n) {
            std::array<std::uint32_t, 1> input{};
            for (unsigned k = 0; k < input.size(); ++k) input[k] = words(family, k);
            const std::array<std::uint32_t, 1> ours{sgn::retail::portable_x87::menu_option_fild_fstp(input[0])},
                reference{static_cast<std::uint32_t>(procedure.run(input[0]))};
            tally.compare(reference, ours, {}, "fild fstp");
#if defined(SGN_TEST_SOURCE_ASM)
            tally.compare(std::array<std::uint32_t, 1>{sgn_menu_option_fild_fstp(input[0])}, ours, {}, "fild fstp native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
