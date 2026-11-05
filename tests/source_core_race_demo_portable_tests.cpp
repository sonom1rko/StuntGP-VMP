#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_core_race_demo_portable.cpp against
// src/source_core_race_demo_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_demo_motion_40ddea(float *, float *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_core_race_demo_portable_tests <src/source_core_race_demo_x64.asm>");
    const auto demo = AsmProcedure::load(argv[1], "sgn_source_demo_motion_40ddea");
    Inputs in{0x40ddea40de2full};
    in.add_boundary(0.35f);
    Tally tally;
    const auto check = [&](float velocity, float offset) {
        std::array<float, 2> ours{velocity, offset}, reference = ours;
        sgn::retail::portable_x87::demo_motion_40ddea(&ours[0], &ours[1]);
        demo.run(address(&reference[0]), address(&reference[1]));
        tally.compare_all_float(reference, ours, "demo motion 40DDEA");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<float, 2> real{velocity, offset};
        sgn_source_demo_motion_40ddea(&real[0], &real[1]);
        tally.compare_all_float(real, ours, "demo motion native");
#endif
    };
    // Directed: the sum exactly 0 (offset = 0.35 - velocity) and sums that round to -0/+0 as binary32.
    for (const float v : {0.35f, 1.0f, 0.0f, std::nextafter(0.35f, 1.0f)})
        for (const float o : {0.0f, -0.0f, 0.35f - v, -(v - 0.35f), std::nextafter(0.35f - v, 1.0f), 0x1p-140f, -0x1p-140f})
            check(v, o);
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000; ++n)
            check(in.draw(family), in.draw(family));
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
