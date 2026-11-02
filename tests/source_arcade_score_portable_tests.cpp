#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_arcade_score_portable.cpp against
// src/source_arcade_score_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t source_frontend_sprite_alpha_438759(std::uint32_t) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_arcade_score_portable_tests <src/source_arcade_score_x64.asm>");
    const auto alpha = AsmProcedure::load(argv[1], "source_frontend_sprite_alpha_438759");
    Inputs in{0x43875943875cull};
    in.add_boundary(1.0f / 255.0f);
    in.add_boundary(0x1p55f);
    Tally tally;
    const auto check = [&](float a) {
        const auto bits = std::bit_cast<std::uint32_t>(a);
        const std::array<std::uint32_t, 1> ours{sgn::retail::portable_x87::frontend_sprite_alpha_438759(bits)},
            reference{static_cast<std::uint32_t>(alpha.run(bits))};
        tally.compare(reference, ours, {}, "sprite alpha 438759");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(std::array<std::uint32_t, 1>{source_frontend_sprite_alpha_438759(bits)}, ours, {}, "sprite alpha native");
#endif
    };
    // Directed: products at integers and halves, and the signed 64-bit limits (255 * 2^55 > 2^63).
    for (const float a : {0.0f, -0.0f, 1.0f, 0.5f, -0.5f, 2.0f / 255.0f, 0x1p55f, -0x1p55f, 0x1.000002p55f, 0x1p56f})
        check(a);
    for (const auto family : all_families)
        for (unsigned n = 0; n < 80000; ++n)
            check(in.draw(family));
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
