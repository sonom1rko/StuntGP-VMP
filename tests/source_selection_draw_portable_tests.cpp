#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/core_math.hpp"
#include "support/x87_word_leaf.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_selection_draw_portable.cpp
// against src/source_selection_draw_x64.asm, run by tests/support/x87_asm_interpreter.hpp with FSIN
// supplied as CORE-MATH cr_sin (decision A), so every other operation is compared bit for bit.
// Built only without MASM.
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_selection_draw_portable_tests <src/source_selection_draw_x64.asm>");
    Inputs in{0x5e1ec7104d4aull};
    Tally tally;
    auto player = AsmProcedure::load(argv[1], "sgn_selection_player_x");
    auto frame = AsmProcedure::load(argv[1], "sgn_selection_frame_xy");
    for (auto *p : {&player, &frame})
        p->set_transcendentals([](double x) { return cr_sin(x); }, [](double x) { return cr_cos(x); });
    // Directed (exact searches with cr_sin): x - (wave + 120) and (x - 140) - wave whose association
    // shows after the binary32 store.
    const std::vector<std::array<std::uint32_t, 3>> directed{{0x4c800001u, 0x3dc6a0f4u, 0}, {0x4c800003u, 0x3dc6a0f4u, 0},
                                                              {0x4311b6acu, 0x3dbcdd43u, 1}, {0x4311427bu, 0x3dad7ac8u, 1}};
    check_word_leaf<3, 1>(tally, in, player, px::selection_player_x, nullptr, {Slot::f32, Slot::f32, Slot::i32}, "selection player x",
                          60000, directed);
    check_word_leaf<4, 2>(tally, in, frame, px::selection_frame_xy, nullptr, {Slot::f32, Slot::i32, Slot::f32, Slot::f32}, "selection frame xy");
    tally.report(false);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
