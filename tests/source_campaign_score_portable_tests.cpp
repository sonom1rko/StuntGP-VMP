#include "sgn/source_menu_portable.hpp"
#include "support/x87_word_leaf.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_campaign_score_portable.cpp
// against src/source_campaign_score_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere
// and, on Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_campaign_score_add_45a52a(const double *, const std::uint32_t *, std::uint32_t *);
extern "C" void sgn_campaign_score_bounds_45a543(const std::uint32_t *, std::uint32_t *);
extern "C" void sgn_campaign_score_y_45a5ad(const std::uint32_t *, std::uint32_t *);
extern "C" void sgn_campaign_score_next_45a5ec(const double *, const std::uint32_t *, std::uint32_t *);
constexpr bool native = true;
#define SGN_REAL(f) f
#else
constexpr bool native = false;
#define SGN_REAL(f) nullptr
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_campaign_score_portable_tests <src/source_campaign_score_x64.asm>");
    Inputs in{0x45a52a45a5ecull};
    Tally tally;
    check_word_leaf<2, 3>(tally, in, AsmProcedure::load(argv[1], "sgn_campaign_score_bounds_45a543"), px::campaign_score_bounds_45a543,
                          SGN_REAL(sgn_campaign_score_bounds_45a543), {Slot::i32, Slot::f32}, "campaign bounds 45A543");
    check_word_leaf<1, 1>(tally, in, AsmProcedure::load(argv[1], "sgn_campaign_score_y_45a5ad"), px::campaign_score_y_45a5ad,
                          SGN_REAL(sgn_campaign_score_y_45a5ad), {Slot::f32}, "campaign y 45A5AD");
    // 45A52A / 45A5EC: binary64 value (widened binary32, raw patterns, binary32 half-ulp offsets).
    const auto add = AsmProcedure::load(argv[1], "sgn_campaign_score_add_45a52a"), next = AsmProcedure::load(argv[1], "sgn_campaign_score_next_45a5ec");
    using Fn = void (*)(const double *, const std::uint32_t *, std::uint32_t *) noexcept;
    using Real = void (*)(const double *, const std::uint32_t *, std::uint32_t *);
    const std::array<std::tuple<const AsmProcedure *, Fn, Real, const char *>, 2> pairs{{
        {&add, px::campaign_score_add_45a52a, SGN_REAL(sgn_campaign_score_add_45a52a), "campaign add 45A52A"},
        {&next, px::campaign_score_next_45a5ec, SGN_REAL(sgn_campaign_score_next_45a5ec), "campaign next 45A5EC"}}};
    for (const auto &[procedure, ours, real, what] : pairs)
        for (const auto family : all_families)
            for (unsigned n = 0; n < 60000; ++n) {
                const auto r = in.next();
                const double value = r % 3 == 0 ? std::bit_cast<double>(in.next())
                                   : r % 3 == 1 ? std::bit_cast<double>(std::bit_cast<std::uint64_t>(double(in.draw(family))) + 0x10000000ull - (r >> 8) % 3)
                                                : double(in.draw(family));
                const auto a = std::bit_cast<std::uint32_t>(in.draw(family));
                const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
                auto mine = start, reference = start;
                ours(&value, &a, mine.data());
                procedure->run(address(&value), address(&a), address(reference.data()));
                tally.compare(reference, mine, {0}, what);
                if (real) {
                    auto native_out = start;
                    real(&value, &a, native_out.data());
                    tally.compare(native_out, mine, {0}, what);
                }
            }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
