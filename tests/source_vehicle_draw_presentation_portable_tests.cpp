#include "sgn/source_vehicle_draw_presentation_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_vehicle_draw_presentation_portable.cpp against
// src/source_vehicle_draw_presentation_x64.asm, run by tests/support/x87_asm_interpreter.hpp
// everywhere and, on Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C"
{
    void sgn_vdp_normalize_44ed40(void *) noexcept;
    void sgn_vdp_steering_44f800(void *, std::uint32_t, const std::uint32_t *) noexcept;
    void sgn_vdp_multiply_44efd0(void *, const void *, const void *) noexcept;
    void sgn_vdp_cross_413b60(void *, const void *) noexcept;
    void sgn_vdp_segment_start(void *, const void *const *) noexcept;
    void sgn_vdp_segment_step(void *, const void *const *) noexcept;
    void sgn_vdp_segment_world(void *, const void *const *) noexcept;
    void sgn_vdp_anchor(void *, const void *const *) noexcept;
    void sgn_vdp_project_415190(void *, const void *const *) noexcept;
    std::uint32_t sgn_vdp_speed_alpha(const void *, void *) noexcept;
    std::uint32_t sgn_vdp_launch_alpha(const void *) noexcept;
    std::uint32_t sgn_vdp_distance_alpha(const void *, const void *) noexcept;
    std::uint32_t sgn_vdp_glow(void *, const void *const *) noexcept;
}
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
using Inputs3 = void (*)(void *, const void *const *) noexcept;
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_vehicle_draw_presentation_portable_tests <src/source_vehicle_draw_presentation_x64.asm>");
    const char *file = argv[1];
    const auto load = [&](const char *name) { return AsmProcedure::load(file, name); };
    const auto normalize = load("sgn_vdp_normalize_44ed40"), steering = load("sgn_vdp_steering_44f800"),
               multiply = load("sgn_vdp_multiply_44efd0"), cross = load("sgn_vdp_cross_413b60"),
               segment_start = load("sgn_vdp_segment_start"), segment_step = load("sgn_vdp_segment_step"),
               segment_world = load("sgn_vdp_segment_world"), anchor = load("sgn_vdp_anchor"),
               project = load("sgn_vdp_project_415190"), speed_alpha = load("sgn_vdp_speed_alpha"),
               launch_alpha = load("sgn_vdp_launch_alpha"), distance_alpha = load("sgn_vdp_distance_alpha"),
               glow = load("sgn_vdp_glow");
    Inputs in{0x44ed40415530ull};
    for (const auto bits : {0x42855555u, 0x3cc49ba6u, 0x428c0000u, 0x3f800000u, 0x3dcccccdu, 0x43400000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;

    // Pointer-list procedures: one output image, inputs drawn per call.
    const auto check_list = [&](const AsmProcedure &procedure, void (*ours_fn)(void *, const void *const *) noexcept,
                                [[maybe_unused]] Inputs3 real_fn, std::vector<std::vector<float>> inputs,
                                std::size_t out_words, const char *what) {
        std::vector<const void *> pointers;
        for (const auto &v : inputs) pointers.push_back(v.data());
        std::vector<float> start(out_words);
        in.fill(start, Family::finite_bits);
        auto ours = start, reference = start;
        ours_fn(ours.data(), pointers.data());
        procedure.run(address(reference.data()), address(pointers.data()));
        const auto bytes = [](const std::vector<float> &v) { return std::span(reinterpret_cast<const std::uint8_t *>(v.data()), v.size() * 4); };
        tally.compare_words(bytes(reference), bytes(ours), [](unsigned) { return true; }, what);
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = start;
        real_fn(real.data(), pointers.data());
        tally.compare_words(bytes(real), bytes(ours), [](unsigned) { return true; }, what);
#endif
    };
    const auto vec = [&](std::size_t n, Family family) {
        std::vector<float> v(n);
        in.fill(v, family);
        return v;
    };
#if defined(SGN_TEST_SOURCE_ASM)
#define SGN_REAL(name) sgn_vdp_##name
#else
#define SGN_REAL(name) nullptr
#endif

    // 415521 glow: sprite record, positions, two phases, trig table.
    const auto check_glow = [&](const std::array<float, 4> &a, const std::array<float, 4> &b, std::uint32_t first,
                                std::uint32_t second, const std::vector<std::uint32_t> &table) {
        const std::array<const void *, 5> pointers{a.data(), b.data(), &first, &second, table.data()};
        const auto start = floats<26>(in, Family::finite_bits);
        auto ours = start, reference = start;
        const Word go{px::vdp_glow(ours.data(), pointers.data())}, gr{static_cast<std::uint32_t>(glow.run(address(reference.data()), address(pointers.data())))};
        tally.compare(gr, go, {}, "glow result");
        tally.compare(reference, ours, {10, 11, 12, 18, 19}, "glow 415521");
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = start;
        tally.compare(Word{sgn_vdp_glow(real.data(), pointers.data())}, go, {}, "glow native result");
        tally.compare(real, ours, {10, 11, 12, 18, 19}, "glow native");
#endif
    };
    // Directed (exact binary64 searches, distance along X only so the sum of squares is exact):
    // the alpha FISTP of the unrounded glow, and table entries that show T*0.01 + (g + g)'s
    // association after the binary32 store.
    {
        std::vector<std::uint32_t> table(10240);
        for (const auto dx : {0x44f1aaaau, 0x45592fffu, 0x452902aau})
            check_glow({std::bit_cast<float>(dx), 0.0f, 0.0f, 0.0f}, {}, 0, 0, table);
        for (const auto &[dx, entry] : std::initializer_list<std::array<std::uint32_t, 2>>{{0x42defe8fu, 0x4372c7a8u}, {0x4224710fu, 0xc31290bbu}}) {
            table[17] = entry;
            check_glow({std::bit_cast<float>(dx), 0.0f, 0.0f, 0.0f}, {}, 17, 0, table);
        }
    }
    // Directed: zero vectors, the speed threshold, the alpha clamps exactly at 0 and 1.
    for (const float s : {0x1.0aaaaap6f, std::nextafter(0x1.0aaaaap6f, 0.0f), std::nextafter(0x1.0aaaaap6f, 100.0f), 108.333336f, 200.0f, Inputs::host_default_nan()}) {
        std::array<float, 2> ours{s, 7.0f}, reference = ours;
        const Word ro{px::vdp_speed_alpha(&ours[0], &ours[1])}, rr{static_cast<std::uint32_t>(speed_alpha.run(address(&reference[0]), address(&reference[1])))};
        tally.compare(rr, ro, {}, "speed alpha result");
        tally.compare_all_float(reference, ours, "speed alpha");
    }
    for (const float d : {0.0f, 1.0f, 0x1p13f, 0x1.86ap13f, 10000.0f, 10001.0f}) {
        const std::array<float, 4> a{d, 0.0f, 0.0f, 0.0f}, b{};
        const Word o{px::vdp_distance_alpha(a.data(), b.data())}, r{static_cast<std::uint32_t>(distance_alpha.run(address(a.data()), address(b.data())))};
        tally.compare(r, o, {0}, "distance alpha directed");
    }

    for (const auto family : all_families) {
        std::vector<std::uint32_t> trig(10240);
        for (auto &t : trig) t = std::bit_cast<std::uint32_t>(in.draw(family));
        for (unsigned n = 0; n < 15000; ++n) {
            { // 44ED40
                const auto start = n % 8 == 0 ? std::array<float, 4>{0.0f, -0.0f, 0.0f, in.draw(family)} : floats<4>(in, family);
                auto ours = start, reference = start;
                px::vdp_normalize_44ed40(ours.data());
                normalize.run(address(reference.data()));
                tally.compare_all_float(reference, ours, "normalize 44ED40");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_vdp_normalize_44ed40(real.data());
                tally.compare_all_float(real, ours, "normalize native");
#endif
            }
            { // 44F800
                const auto word = n % 2 ? std::bit_cast<std::uint32_t>(in.draw(family)) : std::bit_cast<std::uint32_t>(float(in.next() % 20000) / 64.0f - 150.0f);
                const auto start = floats<16>(in, Family::finite_bits);
                auto ours = start, reference = start;
                px::vdp_steering_44f800(ours.data(), word, trig.data());
                steering.run(address(reference.data()), word, address(trig.data()));
                tally.compare_all_float(reference, ours, "steering 44F800");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_vdp_steering_44f800(real.data(), word, trig.data());
                tally.compare_all_float(real, ours, "steering native");
#endif
            }
            { // 44EFD0: three disjoint buffers
                const auto rotation = floats<12>(in, family);
                const auto matrix = floats<16>(in, family);
                const auto start = floats<12>(in, Family::finite_bits);
                auto ours = start, reference = start;
                px::vdp_multiply_44efd0(ours.data(), rotation.data(), matrix.data());
                multiply.run(address(reference.data()), address(rotation.data()), address(matrix.data()));
                tally.compare_all_float(reference, ours, "multiply 44EFD0");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_vdp_multiply_44efd0(real.data(), rotation.data(), matrix.data());
                tally.compare_all_float(real, ours, "multiply native");
#endif
            }
            { // 413B60
                const auto operands = floats<8>(in, family);
                const auto start = floats<8>(in, Family::finite_bits);
                auto ours = start, reference = start;
                px::vdp_cross_413b60(ours.data(), operands.data());
                cross.run(address(reference.data()), address(operands.data()));
                tally.compare_all_float(reference, ours, "cross 413B60");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_vdp_cross_413b60(real.data(), operands.data());
                tally.compare_all_float(real, ours, "cross native");
#endif
            }
            check_list(segment_start, px::vdp_segment_start, SGN_REAL(segment_start), {vec(4, family), vec(12, family), vec(1, family)}, 4, "segment start");
            check_list(segment_step, px::vdp_segment_step, SGN_REAL(segment_step), {vec(4, family), vec(12, family), vec(1, family)}, 12, "segment step");
            check_list(segment_world, px::vdp_segment_world, SGN_REAL(segment_world), {vec(4, family), vec(4, family), vec(4, family), vec(4, family), vec(4, family)}, 4, "segment world");
            check_list(anchor, px::vdp_anchor, SGN_REAL(anchor), {vec(4, family), vec(12, family), vec(1, family)}, 4, "anchor");
            check_list(project, px::vdp_project_415190, SGN_REAL(project_415190), {vec(4, family), vec(12, family), vec(4, family), vec(4, family), vec(4, family), vec(4, family), vec(1, family)}, 4, "project 415190");
            { // speed / launch / distance
                const std::array<float, 2> speed_start{in.draw(family), in.draw(Family::finite_bits)};
                auto ours = speed_start, reference = speed_start;
                const Word so{px::vdp_speed_alpha(&ours[0], &ours[1])}, sr{static_cast<std::uint32_t>(speed_alpha.run(address(&reference[0]), address(&reference[1])))};
                tally.compare(sr, so, {}, "speed alpha result");
                tally.compare_all_float(reference, ours, "speed alpha");
                const auto level = static_cast<std::uint32_t>(in.next() % 3 ? in.next() % 600 : in.next());
                const Word lo{px::vdp_launch_alpha(&level)}, lr{static_cast<std::uint32_t>(launch_alpha.run(address(&level)))};
                tally.compare(lr, lo, {}, "launch alpha");
                const auto a = floats<4>(in, family);
                const auto b = floats<4>(in, family);
                const Word dout{px::vdp_distance_alpha(a.data(), b.data())}, dr{static_cast<std::uint32_t>(distance_alpha.run(address(a.data()), address(b.data())))};
                tally.compare(dr, dout, {0}, "distance alpha");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = speed_start;
                tally.compare(Word{sgn_vdp_speed_alpha(&real[0], &real[1])}, so, {}, "speed native result");
                tally.compare_all_float(real, ours, "speed native");
                tally.compare(Word{sgn_vdp_launch_alpha(&level)}, lo, {}, "launch native");
                tally.compare(Word{sgn_vdp_distance_alpha(a.data(), b.data())}, dout, {0}, "distance native");
#endif
            }
            check_glow(floats<4>(in, family), floats<4>(in, family), static_cast<std::uint32_t>(in.next() % 8192),
                       static_cast<std::uint32_t>(in.next()), trig);
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
