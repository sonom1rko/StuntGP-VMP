#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_native_crt_fpu_portable.cpp against
// src/source_native_crt_fpu_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_crt_probe_464188();
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_native_crt_fpu_portable_tests <src/source_native_crt_fpu_x64.asm>");
    Tally tally;
    const std::array<std::uint32_t, 1> ours{sgn::retail::portable_x87::crt_probe_464188()},
        reference{static_cast<std::uint32_t>(AsmProcedure::load(argv[1], "sgn_crt_probe_464188").run(0))};
    tally.compare(reference, ours, {}, "FDIV probe 464188");
#if defined(SGN_TEST_SOURCE_ASM)
    tally.compare(std::array<std::uint32_t, 1>{sgn_crt_probe_464188()}, ours, {}, "FDIV probe native");
#endif
    // 464176 sets PC to 53 bits and clears the flags: from the premise control word 0x027F it
    // changes nothing, which is why the C++ form is empty.
    const auto precision = AsmProcedure::load(argv[1], "sgn_crt_precision_464176");
    AsmProcedure::Session session;
    precision.run(session, 0);
    const std::array<std::uint32_t, 2> after{session.control(), session.depth()}, expected{0x027fu, 0u};
    tally.compare(expected, after, {}, "precision 464176 keeps 0x027F");
    sgn::retail::portable_x87::crt_precision_464176();
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
