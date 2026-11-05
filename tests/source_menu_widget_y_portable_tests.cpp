#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include "sgn/detail/core_math.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_menu_widget_y_portable.cpp against
// src/source_menu_widget_y_x64.asm, run by tests/support/x87_asm_interpreter.hpp with FSIN/FCOS supplied
// as CORE-MATH cr_sin/cr_cos (decision A), so every other operation is compared bit for bit.
// Built only without MASM (CORE-MATH does not build with MSVC): no comparison with the real FSIN.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_menu_widget_y_43ce02(const std::uint32_t *, std::uint32_t *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_menu_widget_y_portable_tests <src/source_menu_widget_y_x64.asm>");
    auto procedure = AsmProcedure::load(argv[1], "sgn_menu_widget_y_43ce02");
    procedure.set_transcendentals([](double x) { return cr_sin(x); }, [](double x) { return cr_cos(x); });
    Inputs in{0x4101390345ull};
    Tally tally;
    const auto words = [&](Family family, unsigned k) {
        // Integer operands: small signed values, wide ones and the limits; float operands drawn by family.
        const auto r = in.next();
        if (k == 1 || k == 99)
            return r % 4 == 0 ? static_cast<std::uint32_t>(r >> 32) : r % 4 == 1 ? ((r >> 3) % 2 ? 0x7fffffffu : 0x80000000u) : static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 64);
        return std::bit_cast<std::uint32_t>(in.draw(family));
    };
    for (const auto family : all_families)
        for (unsigned n = 0; n < 60000; ++n) {
            std::array<std::uint32_t, 2> input{};
            for (unsigned k = 0; k < input.size(); ++k) input[k] = words(family, k);
            const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
            auto ours = start, reference = start;
            sgn::retail::portable_x87::menu_widget_y_43ce02(input.data(), ours.data());
            procedure.run(address(input.data()), address(reference.data()));
            tally.compare(reference, ours, {0}, "widget y 43CE02");
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
