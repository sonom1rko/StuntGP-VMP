#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_level_settings_portable.cpp against
// src/source_level_settings_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#include "sgn/source_ring_x87_portable.hpp"
#include <filesystem>
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_level_ground_42ccec(std::uint32_t, std::uint32_t, float *);
extern "C" std::uint32_t sgn_source_level_rolling_42cecc(std::uint32_t, std::uint32_t, std::uint32_t *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
// The admission reads the x87 state: each case first pushes 0, 1 or 2 values through the RingX87
// leaves (interpreted from src/source_ring_x87_x64.asm on the same session, and on the software
// unit), runs the level leaf, then pops what it pushed.
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    using sgn::retail::RingX87Op;
    if (argc != 2) throw std::runtime_error("usage: source_level_settings_portable_tests <src/source_level_settings_x64.asm>");
    const auto ring = std::filesystem::path(argv[1]).parent_path() / "source_ring_x87_x64.asm";
    const auto fld = AsmProcedure::load(ring, "sgn_ring_x87n_fld32"), pop = AsmProcedure::load(ring, "sgn_ring_x87n_pop0");
    const auto ground = AsmProcedure::load(argv[1], "sgn_source_level_ground_42ccec"), rolling = AsmProcedure::load(argv[1], "sgn_source_level_rolling_42cecc");
    Inputs in{0x42ccec42ceccull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 60000; ++n) {
            const unsigned depth = n % 7 == 0 ? 1 + n % 2 : 0;
            AsmProcedure::Session session;
            px::ring_x87_state() = {};
            for (unsigned k = 0; k < depth; ++k) { fld.run(session, 0x3f800000u); px::ring_x87_op(RingX87Op::fld32, 0x3f800000u); }
            const auto r = in.next();
            const auto input = r % 3 == 0 ? static_cast<std::uint32_t>(r >> 32) : static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 300);
            const auto scale = std::bit_cast<std::uint32_t>(in.draw(family));
            std::array<std::uint32_t, 2> go{static_cast<std::uint32_t>(in.next()), 0}, gr = go;
            go[1] = px::level_ground_42ccec(input, scale, reinterpret_cast<float *>(&go[0]));
            gr[1] = static_cast<std::uint32_t>(ground.run(session, {input, scale, address(&gr[0])}));
            tally.compare(gr, go, {0}, "level ground 42CCEC");
            std::array<std::uint32_t, 2> ro{static_cast<std::uint32_t>(in.next()), 0}, rr = ro;
            ro[1] = px::level_rolling_42cecc(input, scale, &ro[0]);
            rr[1] = static_cast<std::uint32_t>(rolling.run(session, {input, scale, address(&rr[0])}));
            tally.compare(rr, ro, {}, "level rolling 42CECC");
            for (unsigned k = 0; k < depth; ++k) { pop.run(session, 0); px::ring_x87_op(RingX87Op::pop0, 0); }
#if defined(SGN_TEST_SOURCE_ASM)
            if (depth == 0) {
                std::array<std::uint32_t, 2> gn{go[0], 0}, rn{ro[0], 0};
                gn[1] = sgn_source_level_ground_42ccec(input, scale, reinterpret_cast<float *>(&gn[0]));
                rn[1] = sgn_source_level_rolling_42cecc(input, scale, &rn[0]);
                tally.compare(gn, go, {0}, "level ground native");
                tally.compare(rn, ro, {}, "level rolling native");
            }
#endif
        }
    // TOP != 0 with an empty stack (an empty pop leaves it so): AND EAX,3800h; JNZ rejected. The
    // interpreter refuses stack underflow, so this case is checked against the assembly's reading.
    px::ring_x87_state() = {};
    px::ring_x87_op(RingX87Op::pop0, 0);
    float unused = 0;
    std::uint32_t unused_word = 0;
    const std::array<std::uint32_t, 2> rejected{px::level_ground_42ccec(1, 0x3f800000u, &unused), px::level_rolling_42cecc(1, 0x3f800000u, &unused_word)},
        expected{1, 1};
    tally.compare(expected, rejected, {}, "level admission, TOP 1 empty");
    px::ring_x87_state() = {};
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
