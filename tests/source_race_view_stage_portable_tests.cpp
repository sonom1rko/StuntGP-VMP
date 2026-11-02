#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_race_view_stage_portable.cpp against
// src/source_race_view_stage_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_effect_angle_45e4b3(const float *) noexcept;
extern "C" std::uint32_t sgn_source_effect_alpha_45e5ad(const float *) noexcept;
extern "C" void sgn_source_impact_scale_41606d(const std::int32_t *, const float *, float *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_race_view_stage_portable_tests <src/source_race_view_stage_x64.asm>");
    const auto angle = AsmProcedure::load(argv[1], "sgn_source_effect_angle_45e4b3"), alpha = AsmProcedure::load(argv[1], "sgn_source_effect_alpha_45e5ad"),
               impact = AsmProcedure::load(argv[1], "sgn_source_impact_scale_41606d");
    Inputs in{0x45e4b341606dull};
    for (const float b : {0.25f, 1.0f, 0x1p63f, 0x1p31f}) in.add_boundary(b);
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000; ++n) {
            const float v = in.draw(family);
            const std::array<std::uint32_t, 2> o{px::effect_angle_45e4b3(&v), px::effect_alpha_45e5ad(&v)},
                r{static_cast<std::uint32_t>(angle.run(address(&v))), static_cast<std::uint32_t>(alpha.run(address(&v)))};
            tally.compare(r, o, {}, "effect angle/alpha");
            const auto q = in.next();
            const std::int32_t lifetime = q % 2 ? static_cast<std::int32_t>(q >> 32) : static_cast<std::int32_t>(q >> 40) % 40 - 10;
            const float factor = in.draw(family);
            std::array<float, 1> io{in.draw(Family::finite_bits)}, ir = io;
            px::impact_scale_41606d(&lifetime, &factor, io.data());
            impact.run(address(&lifetime), address(&factor), address(ir.data()));
            tally.compare_all_float(ir, io, "impact scale 41606D");
#if defined(SGN_TEST_SOURCE_ASM)
            tally.compare(std::array<std::uint32_t, 2>{sgn_source_effect_angle_45e4b3(&v), sgn_source_effect_alpha_45e5ad(&v)}, o, {}, "effect native");
            std::array<float, 1> in_{};
            sgn_source_impact_scale_41606d(&lifetime, &factor, in_.data());
            tally.compare_all_float(in_, io, "impact scale native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
