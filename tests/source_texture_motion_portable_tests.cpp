#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_texture_motion_portable.cpp against
// src/source_texture_motion_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_uv_first_4258de(const std::uint32_t *, const void *, float *) noexcept;
extern "C" void sgn_source_uv_record_425904(void *, const float *, std::uint32_t) noexcept;
extern "C" void sgn_source_uv_sky_4259e3(float *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_texture_motion_portable_tests <src/source_texture_motion_x64.asm>");
    const auto first = AsmProcedure::load(argv[1], "sgn_source_uv_first_4258de"), record = AsmProcedure::load(argv[1], "sgn_source_uv_record_425904"),
               sky = AsmProcedure::load(argv[1], "sgn_source_uv_sky_4259e3");
    Inputs in{0x4258de4259e3ull};
    for (const float b : {1.0f, -1.0f, 2.0f, -2.0f}) in.add_boundary(b);
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 60000; ++n) {
            const auto word = std::bit_cast<std::uint32_t>(in.draw(family));
            const auto kind = static_cast<std::uint32_t>(n % 3 == 0 ? 0xffffffffu : in.next());
            std::array<float, 1> fo{in.draw(Family::finite_bits)}, fr = fo;
            const std::array<std::uint32_t, 1> ko{px::uv_first_4258de(&word, &kind, fo.data())},
                kr{static_cast<std::uint32_t>(first.run(address(&word), address(&kind), address(fr.data())))};
            tally.compare(kr, ko, {}, "uv first result");
            tally.compare_all_float(fr, fo, "uv first 4258DE");
            std::array<float, 6> start{};
            in.fill(start, family);
            const float source = n % 8 == 0 ? std::bit_cast<float>(0x7fa00001u) : in.draw(family);
            const auto k = static_cast<std::uint32_t>(n % 2 ? 2 : in.next() % 4);
            auto ro = start, rr = start;
            px::uv_record_425904(ro.data(), &source, k);
            record.run(address(rr.data()), address(&source), k);
            tally.compare(rr, ro, {0, 1, 3, 4, 5, k == 2 ? 0u : 2u}, "uv record 425904"); // word 2: raw move when kind 2
            auto so = start, sr = start;
            px::uv_sky_4259e3(so.data());
            sky.run(address(sr.data()));
            tally.compare_all_float(sr, so, "uv sky 4259E3");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 1> fn{fo[0]};
            fn = fr;
            std::array<float, 1> fnat = std::array<float, 1>{};
            fnat = fr;
            tally.compare(std::array<std::uint32_t, 1>{sgn_source_uv_first_4258de(&word, &kind, fnat.data())}, ko, {}, "uv first native");
            auto rn = start, sn = start;
            sgn_source_uv_record_425904(rn.data(), &source, k);
            sgn_source_uv_sky_4259e3(sn.data());
            tally.compare(rn, ro, {0, 1, 3, 4, 5, k == 2 ? 0u : 2u}, "uv record native");
            tally.compare_all_float(sn, so, "uv sky native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
