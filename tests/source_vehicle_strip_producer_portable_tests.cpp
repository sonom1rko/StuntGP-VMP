#include "sgn/source_vehicle_strip_producer_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_vehicle_strip_producer_portable.cpp against src/source_vehicle_strip_producer_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64 with
// MASM (SGN_TEST_SOURCE_ASM), also against the real assembly. Results returned as
// AH are compared exactly (condition bits and TOP).
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_skid_add(std::uint32_t, std::uint32_t) noexcept;
extern "C" std::uint32_t sgn_source_skid_sub(std::uint32_t, std::uint32_t) noexcept;
extern "C" std::uint32_t sgn_source_skid_mul(std::uint32_t, std::uint32_t) noexcept;
extern "C" std::uint32_t sgn_source_skid_compare(std::uint32_t, std::uint32_t) noexcept;
extern "C" void sgn_source_skid_normalize_44eda0(void *, void *) noexcept;
extern "C" void sgn_source_skid_side_41cb99(const void *, const void *, void *) noexcept;
extern "C" std::uint32_t sgn_source_skid_join_41cc8c(const void *) noexcept;
extern "C" std::uint32_t sgn_source_skid_cumulative_41d06f(void *, std::uint32_t) noexcept;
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
    if (argc != 2) throw std::runtime_error("usage: source_vehicle_strip_producer_portable_tests <src/source_vehicle_strip_producer_x64.asm>");
    const char *file = argv[1];
    const auto add = AsmProcedure::load(file, "sgn_source_skid_add");
    const auto sub = AsmProcedure::load(file, "sgn_source_skid_sub");
    const auto mul = AsmProcedure::load(file, "sgn_source_skid_mul");
    const auto compare = AsmProcedure::load(file, "sgn_source_skid_compare");
    const auto normalize = AsmProcedure::load(file, "sgn_source_skid_normalize_44eda0");
    const auto side = AsmProcedure::load(file, "sgn_source_skid_side_41cb99");
    const auto join = AsmProcedure::load(file, "sgn_source_skid_join_41cc8c");
    const auto cumulative = AsmProcedure::load(file, "sgn_source_skid_cumulative_41d06f");
    Inputs in{0x41cc8c41d06full};
    for (const auto bits : {0x41c80000u, 0x43c80000u, 0x43480000u, 0x41f00000u, 0x40000000u, 0x3f59999au})
        in.add_boundary(std::bit_cast<float>(bits)); // .const values; 30, 2, 0.85 compared by the caller
    Tally tally;
    const auto scalar = [&](auto ours, const AsmProcedure &procedure, std::uint32_t a, std::uint32_t b, bool is_float, const char *what) {
        const Word o{ours(a, b)}, r{static_cast<std::uint32_t>(procedure.run(a, b))};
        if (is_float) tally.compare(r, o, {0}, what); else tally.compare(r, o, {}, what);
    };
    const auto check_join = [&](const std::array<float, 6> &six) {
        const Word o{px::skid_join_41cc8c(six.data())}, r{static_cast<std::uint32_t>(join.run(address(six.data())))};
        tally.compare(r, o, {}, "join 41CC8C");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(Word{sgn_source_skid_join_41cc8c(six.data())}, o, {}, "join native");
#endif
    };
    // Directed: squared distance exactly 400 (20,0,0), just around it, and zero.
    for (const float d : {20.0f, std::nextafter(20.0f, 0.0f), std::nextafter(20.0f, 30.0f), 0.0f})
        check_join({d, 0, 0, 0, 0, 0});
    // Directed: D0 = 20 (400 exactly) with two tiny squares of 1/4 and ~0.39 ulp of 400. The source
    // order (D2*D2 + D1*D1) + D0*D0 adds them first (400 + 1 ulp: greater); any order adding them to
    // 400 one by one absorbs both (exactly 400: equal), so C3 exposes the summation order.
    check_join({20.0f, 0, 0x1p-23f, 0, 1.25f * 0x1p-23f, 0});
    check_join({20.0f, 0, 1.25f * 0x1p-23f, 0, 0x1p-23f, 0});
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 40000; ++n) {
            const auto a = std::bit_cast<std::uint32_t>(in.draw(family)), b = std::bit_cast<std::uint32_t>(in.draw(family));
            scalar(px::skid_add, add, a, b, true, "skid add");
            scalar(px::skid_sub, sub, a, b, true, "skid sub");
            scalar(px::skid_mul, mul, a, b, true, "skid mul");
            scalar(px::skid_compare, compare, a, b, false, "skid compare");
            scalar(px::skid_compare, compare, a, a, false, "skid compare equal");
#if defined(SGN_TEST_SOURCE_ASM)
            tally.compare(Word{sgn_source_skid_add(a, b)}, Word{px::skid_add(a, b)}, {0}, "add native");
            tally.compare(Word{sgn_source_skid_sub(a, b)}, Word{px::skid_sub(a, b)}, {0}, "sub native");
            tally.compare(Word{sgn_source_skid_mul(a, b)}, Word{px::skid_mul(a, b)}, {0}, "mul native");
            tally.compare(Word{sgn_source_skid_compare(a, b)}, Word{px::skid_compare(a, b)}, {}, "compare native");
#endif
            { // 44EDA0: three floats and a length; a zero vector takes the C3 branch.
                auto vector = floats<4>(in, family);
                if (n % 16 == 0) vector[0] = vector[1] = vector[2] = n % 32 ? 0.0f : -0.0f;
                const auto length = floats<1>(in, family);
                auto v_ours = vector, v_ref = vector;
                auto l_ours = length, l_ref = length;
                px::skid_normalize_44eda0(v_ours.data(), l_ours.data());
                normalize.run(address(v_ref.data()), address(l_ref.data()));
                tally.compare_all_float(v_ref, v_ours, "normalize vector");
                tally.compare_all_float(l_ref, l_ours, "normalize length");
#if defined(SGN_TEST_SOURCE_ASM)
                auto v_real = vector;
                auto l_real = length;
                sgn_source_skid_normalize_44eda0(v_real.data(), l_real.data());
                tally.compare_all_float(v_real, v_ours, "normalize native");
                tally.compare_all_float(l_real, l_ours, "normalize length native");
#endif
            }
            { // 41CB99: side = up x step, normalised, scaled by 25.
                const auto up = floats<4>(in, family);
                auto step = floats<4>(in, family);
                if (n % 16 == 0) step = up; // parallel: zero cross product
                const auto sentinel = floats<4>(in, family);
                auto ours = sentinel, reference = sentinel;
                px::skid_side_41cb99(up.data(), step.data(), ours.data());
                side.run(address(up.data()), address(step.data()), address(reference.data()));
                tally.compare_all_float(reference, ours, "side 41CB99");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                sgn_source_skid_side_41cb99(up.data(), step.data(), real.data());
                tally.compare_all_float(real, ours, "side native");
#endif
            }
            check_join(floats<6>(in, family));
            { // 41D06F: cumulative + 200 against a limit.
                const auto start = floats<1>(in, family);
                const auto limit = n % 8 == 0 ? std::bit_cast<std::uint32_t>(static_cast<float>(double(start[0]) + 200.0))
                                              : std::bit_cast<std::uint32_t>(in.draw(family));
                auto ours = start, reference = start;
                const Word o{px::skid_cumulative_41d06f(ours.data(), limit)};
                const Word r{static_cast<std::uint32_t>(cumulative.run(address(reference.data()), limit))};
                tally.compare_all_float(reference, ours, "cumulative value");
                tally.compare(r, o, {}, "cumulative AH");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                tally.compare(Word{sgn_source_skid_cumulative_41d06f(real.data(), limit)}, o, {}, "cumulative native AH");
                tally.compare_all_float(real, ours, "cumulative native value");
#endif
            }
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
