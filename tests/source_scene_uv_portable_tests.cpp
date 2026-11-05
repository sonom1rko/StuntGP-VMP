#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_scene_uv_portable.cpp against
// src/source_scene_uv_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_uv_coordinate_4310a0(void *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_scene_uv_portable_tests <src/source_scene_uv_x64.asm>");
    const auto uv = AsmProcedure::load(argv[1], "sgn_source_uv_coordinate_4310a0");
    Inputs in{0x4310a04310a0ull};
    Tally tally;
    const auto check = [&](float x) {
        std::array<float, 1> ours{x}, reference{x};
        sgn::retail::portable_x87::uv_coordinate_4310a0(ours.data());
        uv.run(address(reference.data()));
        tally.compare_all_float(reference, ours, "uv 4310A0");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<float, 1> real{x};
        sgn_source_uv_coordinate_4310a0(real.data());
        tally.compare_all_float(real, ours, "uv native");
#endif
    };
    // Directed: fractions at the 0.001 / 0.999 thresholds, integers, -0, huge (multi-step FPREM).
    for (const float base : {0.0f, 1.0f, 7.0f, -3.0f, 1024.0f})
        for (const double frac : {0.0, 0.001, 0.999, 0.0005, 0.9995, 0.5})
            for (const float x : {float(base + frac), std::nextafter(float(base + frac), 1e9f), std::nextafter(float(base + frac), -1e9f)})
                check(x);
    for (const float x : {-0.0f, 0x1p100f, -0x1p127f, 0x1p-149f, -0x1p-149f})
        check(x);
    // The caller admits finite coordinates only (see the assembly).
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000;) {
            const float x = in.draw(family);
            if (!std::isfinite(x)) continue;
            check(x);
            ++n;
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
