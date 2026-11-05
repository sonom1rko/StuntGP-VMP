#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_replay_normalize_portable.cpp against
// src/source_replay_normalize_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_replay_normalize_43b470(std::uint8_t *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
// ctest: every 16th of the 2^24 signed-byte vectors plus every vector with components in [-8, 8];
// "--all" runs all 2^24 (done on macOS arm64 for docs/PORTING-STATUS.md, about 4 minutes).
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2 && !(argc == 3 && std::string_view(argv[2]) == "--all"))
        throw std::runtime_error("usage: source_replay_normalize_portable_tests <src/source_replay_normalize_x64.asm> [--all]");
    const bool all = argc == 3;
    const auto small = [](std::uint32_t v) {
        for (unsigned k = 0; k < 3; ++k) {
            const int c = static_cast<std::int8_t>(v >> (8 * k));
            if (c < -8 || c > 8) return false;
        }
        return true;
    };
    const auto normalize = AsmProcedure::load(argv[1], "sgn_replay_normalize_43b470");
    Tally tally;
    for (std::uint32_t v = 0; v < (1u << 24); ++v) {
        if (!all && v % 16 != 0 && !small(v)) continue;
        const std::array<std::uint8_t, 4> start{std::uint8_t(v), std::uint8_t(v >> 8), std::uint8_t(v >> 16), 0x5a};
        auto ours = start, reference = start;
        sgn::retail::portable_x87::replay_normalize_43b470(ours.data());
        normalize.run(address(reference.data()));
        tally.compare(reference, ours, {}, "replay normalize 43B470");
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = start;
        sgn_replay_normalize_43b470(real.data());
        tally.compare(real, ours, {}, "replay normalize native");
#endif
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
