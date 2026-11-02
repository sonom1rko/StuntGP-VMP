#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include "support/x87_word_leaf.hpp"
// NEW (porting macOS/Linux, Fase 2): differential test of src/source_modify_portable.cpp against
// src/source_modify_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_modify_numeric(const std::uint32_t *, std::uint32_t *, std::uint32_t) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_modify_portable_tests <src/source_modify_x64.asm>");
    const auto modify = AsmProcedure::load(argv[1], "sgn_modify_numeric");
    Inputs in{0x0d1f1e0d1f1eull};
    Tally tally;
    // Directed (exact searches): reassociations of expressions 6 and 7 that show after the store.
    for (const auto &[expression, input] : std::initializer_list<std::pair<std::uint32_t, std::array<std::uint32_t, 3>>>{
             {6, {0x00000002u, 0xa596471cu, 0}}, {6, {0x00000004u, 0xa60079cau, 0}},
             {7, {0x00000008u, 0xa69e8bcbu, 0x260f2dc4u}}, {7, {0xffffffffu, 0x254c8b93u, 0xa4cbd798u}}}) {
        // Expression 6/7 read {integer, x, y} as words 0, 1, 2.
        const std::array<std::uint32_t, 3> words{input[0], input[1], input[2]};
        std::array<std::uint32_t, 1> ours{}, reference{};
        sgn::retail::portable_x87::modify_numeric(words.data(), ours.data(), expression);
        modify.run(address(words.data()), address(reference.data()), expression);
        tally.compare(reference, ours, {}, "modify numeric, directed");
    }
    // Expressions 0..15 plus out-of-range selectors (JMP op_15); word 0 is an integer for 0-2, 6, 7.
    for (const std::uint32_t expression : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 0xffffffffu}) {
        const bool integer = expression <= 2 || expression == 6 || expression == 7;
        for (const auto family : all_families)
            for (unsigned n = 0; n < 15000; ++n) {
                const std::array<std::uint32_t, 3> input{draw_slot(in, family, integer ? Slot::i32 : Slot::f32), draw_slot(in, family, Slot::f32),
                                                         draw_slot(in, family, Slot::f32)};
                const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
                auto ours = start, reference = start;
                sgn::retail::portable_x87::modify_numeric(input.data(), ours.data(), expression);
                modify.run(address(input.data()), address(reference.data()), expression);
                tally.compare(reference, ours, {0}, "modify numeric");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_modify_numeric(input.data(), real.data(), expression);
                tally.compare(real, ours, {0}, "modify numeric native");
#endif
            }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
