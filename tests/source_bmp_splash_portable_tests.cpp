#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/core_math.hpp"
#include "support/x87_word_leaf.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_bmp_splash_portable.cpp against
// src/source_bmp_splash_x64.asm, run by tests/support/x87_asm_interpreter.hpp with FSIN supplied as
// CORE-MATH cr_sin (decision A), so every other operation is compared bit for bit. Built only
// without MASM.
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_bmp_splash_portable_tests <src/source_bmp_splash_x64.asm>");
    Inputs in{0x45b66945b6b1ull};
    in.add_boundary(0.5f);
    in.add_boundary(0x1p31f);
    in.add_boundary(0x1p32f);
    Tally tally;
    // Directed: sums at integers and halves, around 2^31 and 2^32 (the low DWORD reloaded signed) and 2^63.
    std::vector<std::array<std::uint32_t, 2>> directed;
    for (const float a : {0.5f, -0.5f, 1.0f, 0x1p31f, -0x1p31f, 0x1p32f, 0x1.000002p32f, 0x1.fffffep31f, 0x1p63f, -0x1p63f, 0x1p64f})
        for (const float b : {0.0f, -0.0f, 0.25f, -0.25f})
            directed.push_back({std::bit_cast<std::uint32_t>(a), std::bit_cast<std::uint32_t>(b)});
    check_word_leaf<2, 1>(tally, in, AsmProcedure::load(argv[1], "sgn_bmp_splash_fraction_45b669"), px::bmp_splash_fraction_45b669,
                          nullptr, {Slot::f32, Slot::f32}, "splash fraction 45B669", 60000, directed);
    auto y = AsmProcedure::load(argv[1], "sgn_bmp_splash_y_45b6b1");
    y.set_transcendentals([](double x) { return cr_sin(x); }, [](double x) { return cr_cos(x); });
    check_word_leaf<2, 1>(tally, in, y, px::bmp_splash_y_45b6b1, nullptr, {Slot::f32, Slot::f32}, "splash y 45B6B1");
    tally.report(false);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
