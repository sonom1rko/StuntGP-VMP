#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_application_clock_portable.cpp against
// src/source_application_clock_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" float source_application_frame_scale_x87(std::uint32_t milliseconds);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_application_clock_portable_tests <src/source_application_clock_x64.asm>");
    const auto clock = AsmProcedure::load(argv[1], "source_application_frame_scale_x87");
    Inputs in{0x44e64944e669ull};
    Tally tally;
    const auto check = [&](std::uint32_t ms) {
        const std::array<float, 1> ours{sgn::retail::portable_x87::application_frame_scale(ms)};
        const std::array<std::uint32_t, 1> reference{clock.run_float({ms})};
        tally.compare(reference, std::array<std::uint32_t, 1>{std::bit_cast<std::uint32_t>(ours[0])}, {}, "frame scale 44E649");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare_all_float(std::array<float, 1>{source_application_frame_scale_x87(ms)}, ours, "frame scale native");
#endif
    };
    for (const std::uint32_t ms : {0u, 1u, 16u, 17u, 33u, 1000u, 0x7fffffffu, 0x80000000u, 0xffffffffu})
        check(ms);
    for (unsigned n = 0; n < 400000; ++n) {
        const auto r = in.next();
        check(r % 3 == 0 ? static_cast<std::uint32_t>(r >> 32) : static_cast<std::uint32_t>(r >> 40) % (r % 3 == 1 ? 200 : 100000));
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
