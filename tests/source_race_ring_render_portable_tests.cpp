#include "sgn/source_race_ring_render_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_race_ring_render_portable.cpp
// against src/source_race_ring_render_x64.asm, run by tests/support/x87_asm_interpreter.hpp
// everywhere and, on Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_ring_nonzero_41f313(const float *) noexcept;
extern "C" std::uint32_t sgn_source_ring_depth_41ee19(const void *) noexcept;
extern "C" void sgn_source_ring_mul_float(const float *, const float *, float *) noexcept;
extern "C" void sgn_source_ring_mul_extended(const float *, const float *, void *) noexcept;
extern "C" std::uint32_t sgn_source_ring_mul_integer(const float *, const float *) noexcept;
extern "C" std::uint32_t sgn_source_ring_uint_alpha(const std::uint32_t *, const float *) noexcept;
extern "C" void sgn_source_ring_world_point_41e792(const SourceRingPointInputs *, void *) noexcept;
extern "C" void sgn_source_ring_screen_head_41ee41(const SourceRingScreenInputs *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

namespace {
using namespace sgn::test::x87;
namespace px = sgn::retail::portable_x87;
using Word = std::array<std::uint32_t, 1>;
template <std::size_t N> std::array<float, N> floats(Inputs &in, Family family) {
    std::array<float, N> v{};
    in.fill(v, family);
    return v;
}
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_race_ring_render_portable_tests <src/source_race_ring_render_x64.asm>");
    const char *file = argv[1];
    const auto nonzero = AsmProcedure::load(file, "sgn_source_ring_nonzero_41f313");
    const auto depth = AsmProcedure::load(file, "sgn_source_ring_depth_41ee19");
    const auto mul_float = AsmProcedure::load(file, "sgn_source_ring_mul_float");
    const auto mul_extended = AsmProcedure::load(file, "sgn_source_ring_mul_extended");
    const auto mul_integer = AsmProcedure::load(file, "sgn_source_ring_mul_integer");
    const auto uint_alpha = AsmProcedure::load(file, "sgn_source_ring_uint_alpha");
    const auto world_point = AsmProcedure::load(file, "sgn_source_ring_world_point_41e792");
    const auto screen_head = AsmProcedure::load(file, "sgn_source_ring_screen_head_41ee41");
    Inputs in{0x41e79241ee41ull};
    for (const auto bits : {0x3f800000u, 0x42c80000u, 0x4f000000u, 0xcf000000u, 0x5f000000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;

    const auto check_scalar = [&](float a, float b) {
        const Word nz_o{px::ring_nonzero_41f313(&a)}, nz_r{static_cast<std::uint32_t>(nonzero.run(address(&a)))};
        tally.compare(nz_r, nz_o, {}, "nonzero 41F313");
        const std::array<float, 4> point{b, b, a, b};
        const Word d_o{px::ring_depth_41ee19(point.data())}, d_r{static_cast<std::uint32_t>(depth.run(address(point.data())))};
        tally.compare(d_r, d_o, {}, "depth 41EE19");
        std::array<float, 1> mo{}, mr{};
        px::ring_mul_float(&a, &b, mo.data());
        mul_float.run(address(&a), address(&b), address(mr.data()));
        tally.compare_all_float(mr, mo, "mul float");
        std::array<std::uint16_t, 6> eo{}, er{}; // TBYTE + 2 untouched bytes
        px::ring_mul_extended(&a, &b, eo.data());
        mul_extended.run(address(&a), address(&b), address(er.data()));
        tally.compare(er, eo, {}, "mul extended");
        const Word io{px::ring_mul_integer(&a, &b)}, ir{static_cast<std::uint32_t>(mul_integer.run(address(&a), address(&b)))};
        tally.compare(ir, io, {}, "mul integer");
        const auto alpha = std::bit_cast<std::uint32_t>(a);
        const Word ao{px::ring_uint_alpha(&alpha, &b)}, ar{static_cast<std::uint32_t>(uint_alpha.run(address(&alpha), address(&b)))};
        tally.compare(ar, ao, {}, "uint alpha");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(Word{sgn_source_ring_nonzero_41f313(&a)}, nz_o, {}, "nonzero native");
        tally.compare(Word{sgn_source_ring_depth_41ee19(point.data())}, d_o, {}, "depth native");
        std::array<float, 1> mn{};
        sgn_source_ring_mul_float(&a, &b, mn.data());
        tally.compare_all_float(mn, mo, "mul float native");
        std::array<std::uint16_t, 6> en{};
        sgn_source_ring_mul_extended(&a, &b, en.data());
        tally.compare(en, eo, {}, "mul extended native");
        tally.compare(Word{sgn_source_ring_mul_integer(&a, &b)}, io, {}, "mul integer native");
        tally.compare(Word{sgn_source_ring_uint_alpha(&alpha, &b)}, ao, {}, "uint alpha native");
#endif
    };
    // Directed: zero, the [0,1] depth limits, integers at the chop boundaries, large alphas.
    for (const float a : {0.0f, -0.0f, 1.0f, std::nextafter(1.0f, 2.0f), std::nextafter(0.0f, -1.0f), 0x1p-149f,
                          Inputs::host_default_nan(), 0x1p62f, -0x1p63f, std::nextafter(0x1p63f, 0.0f), 0x1p63f})
        for (const float b : {1.0f, -1.0f, 0.5f, 0x1p-32f, 0x1p31f})
            check_scalar(a, b);

    for (const auto family : all_families) {
        for (unsigned n = 0; n < 40000; ++n) {
            check_scalar(in.draw(family), in.draw(family));
            { // 41E792: shape, 3x4 matrix, ring point, width; 4-word output (W untouched).
                const auto shape = floats<4>(in, family);
                const auto matrix = floats<12>(in, family);
                const auto point = floats<4>(in, family);
                const float width = in.draw(family);
                const SourceRingPointInputs inputs{shape.data(), matrix.data(), point.data(), &width};
                const auto sentinel = floats<4>(in, Family::finite_bits);
                auto ours = sentinel, reference = sentinel;
                px::ring_world_point_41e792(&inputs, ours.data());
                world_point.run(address(&inputs), address(reference.data()));
                tally.compare_all_float(reference, ours, "world point 41E792");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                sgn_source_ring_world_point_41e792(&inputs, real.data());
                tally.compare_all_float(real, ours, "world point native");
#endif
            }
            { // 41EE41: profile words 0x100/0x104, ring point, scale; frame below the logical EBP.
                std::array<float, 0x42> profile{};
                profile[0x40] = in.draw(family);
                profile[0x41] = in.draw(family);
                const auto point = floats<4>(in, family);
                const float scale = in.draw(family);
                const auto sentinel = floats<0x42>(in, Family::finite_bits);
                auto ours = sentinel, reference = sentinel;
                const SourceRingScreenInputs o{profile.data(), point.data(), &scale, ours.data() + 0x42},
                    r{profile.data(), point.data(), &scale, reference.data() + 0x42};
                px::ring_screen_head_41ee41(&o);
                screen_head.run(address(&r));
                tally.compare_all_float(reference, ours, "screen head 41EE41");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                const SourceRingScreenInputs nat{profile.data(), point.data(), &scale, real.data() + 0x42};
                sgn_source_ring_screen_head_41ee41(&nat);
                tally.compare_all_float(real, ours, "screen head native");
#endif
            }
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
