#include "sgn/source_part_vertices_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_part_vertices_portable.cpp against src/source_part_vertices_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly. The 32-byte
// output is compared whole: X/Y/Z/W bit for bit (NaN counted apart), the clip
// mask halfword exactly, and every byte the source does not write unchanged.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_part_vertex_clipped_429544(const float *, const void *, const float *, void *) noexcept;
extern "C" void sgn_source_part_vertex_inside_429673(const float *, const void *, const float *, void *) noexcept;
#endif

int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace portable = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_part_vertices_portable_tests <src/source_part_vertices_x64.asm>");
    const auto clipped_asm = AsmProcedure::load(argv[1], "sgn_source_part_vertex_clipped_429544");
    const auto inside_asm = AsmProcedure::load(argv[1], "sgn_source_part_vertex_inside_429673");
    if (clipped_asm.size() != 81 || inside_asm.size() != 44) throw std::runtime_error("unexpected procedure length: the .asm changed");
    Inputs inputs{0x429544429673ull};
    Tally tally;
    using Image = std::array<std::uint32_t, 8>;
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 50000; ++n) {
            std::array<float, 16> model_view{};
            std::array<float, 3> xyz{};
            std::array<float, 5> values{};
            inputs.fill(model_view, family); inputs.fill(xyz, family); inputs.fill(values, family);
            Image sentinel{};
            for (auto &w : sentinel) w = static_cast<std::uint32_t>(inputs.next()); // bytes the source must keep
            const auto run = [&](auto portable_call, const AsmProcedure &procedure, auto native_call, const char *name) {
                Image portable_out = sentinel, interpreted = sentinel;
                portable_call(model_view.data(), xyz.data(), values.data(), portable_out.data());
                procedure.run(address(model_view.data()), address(xyz.data()), address(values.data()), address(interpreted.data()));
                tally.compare(interpreted, portable_out, {0, 1, 2, 7}, name);
#if defined(SGN_TEST_SOURCE_ASM)
                Image native = sentinel;
                native_call(model_view.data(), xyz.data(), values.data(), native.data());
                tally.compare(native, portable_out, {0, 1, 2, 7}, name);
#else
                (void)native_call;
#endif
            };
#if defined(SGN_TEST_SOURCE_ASM)
            run(portable::part_vertex_clipped_429544, clipped_asm, sgn_source_part_vertex_clipped_429544, "clipped 429544");
            run(portable::part_vertex_inside_429673, inside_asm, sgn_source_part_vertex_inside_429673, "inside 429673");
#else
            run(portable::part_vertex_clipped_429544, clipped_asm, nullptr, "clipped 429544");
            run(portable::part_vertex_inside_429673, inside_asm, nullptr, "inside 429673");
#endif
        }
    }
#if defined(SGN_TEST_SOURCE_ASM)
    tally.report(true);
#else
    tally.report(false);
#endif
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
