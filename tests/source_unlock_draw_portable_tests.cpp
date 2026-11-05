#include "sgn/source_menu_portable.hpp"
#include "support/x87_word_leaf.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_unlock_draw_portable.cpp against
// src/source_unlock_draw_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on
// Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_unlock_x_45dfc5(const std::uint32_t *, std::uint32_t *) noexcept;
extern "C" void sgn_unlock_rect_45e006(const std::uint32_t *, std::uint32_t *) noexcept;
constexpr bool native = true;
#define SGN_REAL(f) f
#else
constexpr bool native = false;
#define SGN_REAL(f) nullptr
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_unlock_draw_portable_tests <src/source_unlock_draw_x64.asm>");
    Inputs in{0x45dfc545e006ull};
    in.add_boundary(290.0f);
    Tally tally;
    check_word_leaf<2, 1>(tally, in, AsmProcedure::load(argv[1], "sgn_unlock_x_45dfc5"), px::unlock_x_45dfc5,
                          SGN_REAL(sgn_unlock_x_45dfc5), {Slot::i32, Slot::f32}, "unlock x 45DFC5");
    check_word_leaf<2, 4>(tally, in, AsmProcedure::load(argv[1], "sgn_unlock_rect_45e006"), px::unlock_rect_45e006,
                          SGN_REAL(sgn_unlock_rect_45e006), {Slot::f32, Slot::i32}, "unlock rect 45E006");
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
