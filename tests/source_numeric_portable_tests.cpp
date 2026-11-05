#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include "sgn/source_ring_x87_portable.hpp"
#include <filesystem>
// NEW (porting macOS/Linux, Fase 2): differential test of src/source_numeric_portable.cpp against
// src/source_numeric_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
// The viewport admission and the control word live on the x87 unit: each case first prepares the
// interpreted host session and the software unit the same way (stack depth through the RingX87
// leaves, control word through the write leaf), then runs 424BD0 on both.
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    using sgn::retail::RingX87Op;
    if (argc != 2) throw std::runtime_error("usage: source_numeric_portable_tests <src/source_numeric_x64.asm>");
    const auto ring = std::filesystem::path(argv[1]).parent_path() / "source_ring_x87_x64.asm";
    const auto fld = AsmProcedure::load(ring, "sgn_ring_x87n_fld32"), pop = AsmProcedure::load(ring, "sgn_ring_x87n_pop0");
    const auto read = AsmProcedure::load(argv[1], "sgn_source_read_x87_control"), write = AsmProcedure::load(argv[1], "sgn_source_write_x87_control"),
               viewport = AsmProcedure::load(argv[1], "sgn_source_viewport_424bd0");
    Inputs in{0x424bd0429510ull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 20000; ++n) {
            AsmProcedure::Session session;
            px::ring_x87_state() = {};
            // Control words the unit accepts: 0x027F with the RC field and the reserved bits varied.
            const auto control = static_cast<std::uint16_t>(0x027fu | (n % 4) << 10 | (n % 3 == 0 ? 0x1000u : 0u));
            write.run(session, control);
            px::write_x87_control(control);
            const std::array<std::uint32_t, 2> cr{static_cast<std::uint32_t>(read.run(session, 0) & 0xffff), session.control()},
                co{px::read_x87_control(), px::ring_x87_state().control};
            tally.compare(cr, co, {}, "control word read/write");
            // 424BD0 computes under RC nearest (the boundary of the software unit): restore it.
            const auto nearest = static_cast<std::uint16_t>(control & ~0x0c00u);
            write.run(session, nearest);
            px::write_x87_control(nearest);
            const unsigned depth = n % 11 == 0 ? 1 : 0;
            for (unsigned k = 0; k < depth; ++k) { fld.run(session, 0x3f800000u); px::ring_x87_op(RingX87Op::fld32, 0x3f800000u); }
            // Viewport: 32-word state, raw X/Y arguments, expected control word (mostly the actual one).
            std::array<float, 32> start{};
            in.fill(start, family);
            const auto x = n % 17 == 0 ? 0x7fa00001u : std::bit_cast<std::uint32_t>(in.draw(family)), // raw origin copies
                y = n % 19 == 0 ? 0xffa00002u : std::bit_cast<std::uint32_t>(in.draw(family));
            const auto expected = static_cast<std::uint16_t>(n % 13 == 0 ? nearest ^ 0x0400u : n % 23 == 0 ? nearest ^ 0x1000u : nearest);
            const bool observe = n % 2 == 0;
            std::array<std::uint32_t, 21> obs_o{}, obs_r{};
            auto ours = start, reference = start;
            px::SourceViewportNativeCall co_call{expected, 0, 0, observe ? obs_o.data() : nullptr},
                cr_call{expected, 0, 0, observe ? obs_r.data() : nullptr};
            const std::array<std::uint32_t, 1> ro{px::viewport_424bd0(ours.data(), x, y, &co_call)},
                rr{static_cast<std::uint32_t>(viewport.run(session, {address(reference.data()), x, y, address(&cr_call)}))};
            tally.compare(rr, ro, {}, "viewport 424BD0 result");
            tally.compare(reference, ours, {4, 5}, "viewport 424BD0 state"); // 4, 5: binary32 X/Y; 20, 21 raw: strict
            tally.compare(std::array<std::uint32_t, 2>{cr_call.incoming_cw, cr_call.snapshot_valid},
                          std::array<std::uint32_t, 2>{co_call.incoming_cw, co_call.snapshot_valid}, {}, "viewport call record");
            // Observer: all words but the MXCSR ones (19 and 20; no MXCSR on arm64, not modelled by the interpreter).
            obs_o[19] = obs_r[19] = obs_o[20] = obs_r[20] = 0;
            tally.compare(obs_r, obs_o, {13, 15}, "viewport observer"); // 13, 15: readbacks of the binary32 X/Y stores
            for (unsigned k = 0; k < depth; ++k) { pop.run(session, 0); px::ring_x87_op(RingX87Op::pop0, 0); }
        }
    px::ring_x87_state() = {};
    tally.report(false);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
