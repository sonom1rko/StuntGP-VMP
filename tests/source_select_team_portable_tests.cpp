#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_select_team_portable.cpp against
// src/source_select_team_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_select_team_index_45b831(const std::uint32_t *, std::uint32_t *);
extern "C" void sgn_select_team_strip_45ba34(const std::uint32_t *, std::uint32_t *);
extern "C" void sgn_select_team_next_45ba89(const std::uint32_t *, std::uint32_t *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_select_team_portable_tests <src/source_select_team_x64.asm>");
    using Fn = void (*)(const std::uint32_t *, std::uint32_t *) noexcept;
    struct Leaf { const char *name; Fn ours; void (*real)(const std::uint32_t *, std::uint32_t *); bool integer; };
    const std::array<Leaf, 3> leaves{{
#if defined(SGN_TEST_SOURCE_ASM)
        {"sgn_select_team_index_45b831", px::select_team_index_45b831, sgn_select_team_index_45b831, true},
        {"sgn_select_team_strip_45ba34", px::select_team_strip_45ba34, sgn_select_team_strip_45ba34, false},
        {"sgn_select_team_next_45ba89", px::select_team_next_45ba89, sgn_select_team_next_45ba89, false}}};
#else
        {"sgn_select_team_index_45b831", px::select_team_index_45b831, nullptr, true},
        {"sgn_select_team_strip_45ba34", px::select_team_strip_45ba34, nullptr, false},
        {"sgn_select_team_next_45ba89", px::select_team_next_45ba89, nullptr, false}}};
#endif
    Inputs in{0x45b83145ba34ull};
    in.add_boundary(std::bit_cast<float>(0x438c0000u));
    in.add_boundary(std::bit_cast<float>(0x43a00000u) / std::bit_cast<float>(0x438c0000u));
    Tally tally;
    for (const auto &leaf : leaves) {
        const auto procedure = AsmProcedure::load(argv[1], leaf.name);
        for (const auto family : all_families)
            for (unsigned n = 0; n < 60000; ++n) {
                const auto r = in.next();
                const std::uint32_t input = leaf.integer ? (r % 2 ? static_cast<std::uint32_t>(r >> 32) : static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 40))
                                                         : std::bit_cast<std::uint32_t>(in.draw(family));
                const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
                auto ours = start, reference = start;
                leaf.ours(&input, ours.data());
                procedure.run(address(&input), address(reference.data()));
                tally.compare(reference, ours, {0}, leaf.name);
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                leaf.real(&input, real.data());
                tally.compare(real, ours, {0}, leaf.name);
#endif
            }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
