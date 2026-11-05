#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_vehicle_bootstrap_portable.cpp against
// src/source_vehicle_bootstrap_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_bootstrap_maximum_z(float *, const float *);
extern "C" void sgn_bootstrap_negate_x(float *);
extern "C" void sgn_bootstrap_extent(const float *, float *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_vehicle_bootstrap_portable_tests <src/source_vehicle_bootstrap_x64.asm>");
    const auto maximum = AsmProcedure::load(argv[1], "sgn_bootstrap_maximum_z"), negate = AsmProcedure::load(argv[1], "sgn_bootstrap_negate_x"),
               extent = AsmProcedure::load(argv[1], "sgn_bootstrap_extent");
    Inputs in{0x0b0075712a9ull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000; ++n) {
            const float a = in.draw(family), b = n % 8 == 0 ? a : in.draw(family);
            std::array<float, 1> mo{a}, mr{a}, no{a}, nr{a}, eo{in.draw(Family::finite_bits)}, er = eo;
            px::bootstrap_maximum_z(mo.data(), &b);
            maximum.run(address(mr.data()), address(&b));
            tally.compare_all_float(mr, mo, "maximum z");
            px::bootstrap_negate_x(no.data());
            negate.run(address(nr.data()));
            tally.compare_all_float(nr, no, "negate x");
            px::bootstrap_extent(&a, eo.data());
            extent.run(address(&a), address(er.data()));
            tally.compare_all_float(er, eo, "extent");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 1> mn{a}, nn{a}, en{};
            sgn_bootstrap_maximum_z(mn.data(), &b);
            sgn_bootstrap_negate_x(nn.data());
            sgn_bootstrap_extent(&a, en.data());
            tally.compare_all_float(mn, mo, "maximum native");
            tally.compare_all_float(nn, no, "negate native");
            tally.compare_all_float(en, eo, "extent native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
