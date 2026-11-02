#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_trail_packet_writer_portable.cpp against
// src/source_trail_packet_writer_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_trail_vertex_4344ad(const SourceTrailBillboardInputs *, void *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_trail_packet_writer_portable_tests <src/source_trail_packet_writer_x64.asm>");
    const auto vertex = AsmProcedure::load(argv[1], "sgn_source_trail_vertex_4344ad");
    Inputs in{0x4344ad43452dull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 60000; ++n) {
            std::array<float, 8> trail{};   // position 0..0xC, scale 0x10..0x1C
            std::array<float, 4> rectangle{};
            std::array<float, 12> matrix{};
            in.fill(trail, family);
            in.fill(rectangle, family);
            in.fill(matrix, family);
            const SourceTrailBillboardInputs inputs{reinterpret_cast<const sgn::retail::SourceTrailPolygon *>(trail.data()),
                                                    reinterpret_cast<const std::uint32_t *>(rectangle.data()), matrix.data()};
            std::array<float, 4> start{};
            in.fill(start, Family::finite_bits);
            auto ours = start, reference = start;
            sgn::retail::portable_x87::trail_vertex_4344ad(&inputs, ours.data());
            vertex.run(address(&inputs), address(reference.data()));
            tally.compare_all_float(reference, ours, "trail vertex 4344AD");
#if defined(SGN_TEST_SOURCE_ASM)
            auto real = start;
            sgn_source_trail_vertex_4344ad(&inputs, real.data());
            tally.compare_all_float(real, ours, "trail vertex native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
