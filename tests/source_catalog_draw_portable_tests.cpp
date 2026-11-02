#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"


// NEW (porting macOS/Linux, Fase 2): differential test of src/source_catalog_draw_portable.cpp against
// src/source_catalog_draw_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_catalog_coordinate_4528c6(const std::uint32_t *, std::uint32_t *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_catalog_draw_portable_tests <src/source_catalog_draw_x64.asm>");
    auto procedure = AsmProcedure::load(argv[1], "sgn_catalog_coordinate_4528c6");

    Inputs in{0x2742452462ull};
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
            std::array<std::uint32_t, 3> input{};
            for (unsigned k = 0; k < input.size(); ++k) input[k] = words(family, k);
            const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
            auto ours = start, reference = start;
            sgn::retail::portable_x87::catalog_coordinate_4528c6(input.data(), ours.data());
            procedure.run(address(input.data()), address(reference.data()));
            tally.compare(reference, ours, {0}, "catalog 4528C6");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<std::uint32_t, 1> real = start;
            sgn_catalog_coordinate_4528c6(input.data(), real.data());
            tally.compare(real, ours, {0}, "catalog 4528C6");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
