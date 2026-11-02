#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/core_math.hpp"
#include "support/x87_word_leaf.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_enter_name_portable.cpp against
// src/source_enter_name_x64.asm, run by tests/support/x87_asm_interpreter.hpp with FSIN supplied as
// CORE-MATH cr_sin (decision A), so every other operation is compared bit for bit. Built only
// without MASM.
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_enter_name_portable_tests <src/source_enter_name_x64.asm>");
    Inputs in{0x4546ad43d8f0ull};
    for (const float b : {1.0f, 0.5f, 224.0f}) in.add_boundary(b);
    Tally tally;
    const auto load = [&](const char *name) {
        auto p = AsmProcedure::load(argv[1], name);
        p.set_transcendentals([](double x) { return cr_sin(x); }, [](double x) { return cr_cos(x); });
        return p;
    };
    // 43D8F0 directed: equal values, steps equal to the distance, NaN step, signed zeros.
    std::vector<std::array<std::uint32_t, 3>> linear_directed;
    for (const float a : {0.0f, -0.0f, 1.0f, 3.0f, -2.0f})
        for (const float b : {0.0f, -0.0f, 1.0f, 3.0f, -2.0f})
            for (const float c : {0.0f, 1.0f, 2.0f, 5.0f, Inputs::host_default_nan(), 0x1p-149f})
                linear_directed.push_back({std::bit_cast<std::uint32_t>(a), std::bit_cast<std::uint32_t>(b), std::bit_cast<std::uint32_t>(c)});
    std::vector<std::array<std::uint32_t, 1>> fraction_directed;
    for (const float a : {0.0f, -0.0f, 0.98f, 0x1p31f, -0x1p31f, 0x1p32f, 0x1p63f, -0x1p64f})
        fraction_directed.push_back({std::bit_cast<std::uint32_t>(a)});
    check_word_leaf<1, 1>(tally, in, load("sgn_enter_name_fraction"), px::enter_name_fraction, nullptr, {Slot::f32}, "enter fraction", 60000, fraction_directed);
    check_word_leaf<3, 1>(tally, in, load("sgn_enter_name_linear_43d8f0"), px::enter_name_linear_43d8f0, nullptr, {Slot::f32, Slot::f32, Slot::f32}, "enter linear 43D8F0", 60000, linear_directed);
    check_word_leaf<1, 1>(tally, in, load("sgn_enter_name_integer_float"), px::enter_name_integer_float, nullptr, {Slot::i32}, "enter integer float");
    check_word_leaf<2, 6>(tally, in, load("sgn_enter_name_layout"), px::enter_name_layout, nullptr, {Slot::f32, Slot::f32}, "enter layout");
    check_word_leaf<2, 1>(tally, in, load("sgn_enter_name_cell"), px::enter_name_cell, nullptr, {Slot::f32, Slot::f32}, "enter cell");
    check_word_leaf<2, 3>(tally, in, load("sgn_enter_name_edit_panel"), px::enter_name_edit_panel, nullptr, {Slot::f32, Slot::f32}, "enter edit panel");
    check_word_leaf<1, 1>(tally, in, load("sgn_enter_name_player_x"), px::enter_name_player_x, nullptr, {Slot::f32}, "enter player x");
    tally.report(false);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
