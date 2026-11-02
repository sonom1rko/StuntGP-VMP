#include "sgn/source_vehicle_draw_graph_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_vehicle_draw_graph_portable.cpp against src/source_vehicle_draw_graph_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64 with
// MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_vehicle_detail_42b580(const void *, const void *, const void *, const void *,
                                                          const std::uint32_t *) noexcept;
extern "C" void sgn_source_vehicle_shadow_pose_41c44c(void *, const void *const *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

namespace {
using namespace sgn::test::x87;
namespace px = sgn::retail::portable_x87;
template <std::size_t N> std::array<float, N> floats(Inputs &in, Family family) {
    std::array<float, N> v{};
    in.fill(v, family);
    return v;
}
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_vehicle_draw_graph_portable_tests <src/source_vehicle_draw_graph_x64.asm>");
    const auto detail = AsmProcedure::load(argv[1], "sgn_source_vehicle_detail_42b580");
    const auto shadow = AsmProcedure::load(argv[1], "sgn_source_vehicle_shadow_pose_41c44c");
    Inputs in{0x42b58041c44cull};
    for (const auto bits : {0x404ccccdu, 0x459c4000u, 0x461c4000u, 0x453b8000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;
    const std::array<std::uint32_t, 9> quality_values{0, 24, 25, 26, 49, 50, 51, 1000, 0xffffffffu};
    const auto check_detail = [&](const auto &point, const auto &camera, const auto &forward, float lens, std::uint32_t quality) {
        const std::array<std::uint32_t, 1> ours{px::vehicle_detail_42b580(point.data(), camera.data(), forward.data(), &lens, &quality)};
        const std::array<std::uint32_t, 1> reference{static_cast<std::uint32_t>(detail.run(
            {address(point.data()), address(camera.data()), address(forward.data()), address(&lens), address(&quality)}))};
        tally.compare(reference, ours, {}, "detail 42B580");
#if defined(SGN_TEST_SOURCE_ASM)
        const std::array<std::uint32_t, 1> real{sgn_source_vehicle_detail_42b580(point.data(), camera.data(), forward.data(), &lens, &quality)};
        tally.compare(real, ours, {}, "detail 42B580 native");
#endif
    };
    // Directed: depth exactly at, just below and just above each threshold.
    for (const float threshold : {3000.0f, 5000.0f, 10000.0f})
        for (const float x : {std::nextafter(threshold, 0.0f), threshold, std::nextafter(threshold, 1e9f)})
            for (const auto quality : quality_values)
                check_detail(std::array<float, 3>{x, 0, 0}, std::array<float, 3>{}, std::array<float, 3>{1, 0, 0},
                             std::bit_cast<float>(0x404ccccdu), quality);
    // Directed: lenses where 3.2/lens is inexact, X stepped ulp by ulp across the X that
    // puts the depth on each threshold, so the order (T*3.2)/lens decides the level.
    for (const float threshold : {3000.0f, 5000.0f, 10000.0f})
        for (const float lens : {0.3f, 0.5f, 1.5f, 3.0f, 7.0f}) {
            float x = static_cast<float>(threshold * double(lens) / double(std::bit_cast<float>(0x404ccccdu)));
            for (int k = 0; k < 4; ++k) x = std::nextafter(x, 0.0f);
            for (int k = 0; k < 9; ++k, x = std::nextafter(x, 1e9f))
                check_detail(std::array<float, 3>{x, 0, 0}, std::array<float, 3>{}, std::array<float, 3>{1, 0, 0}, lens, 50u);
        }
    // Directed: T composed to double resolution so that (T*3.2)/lens and T*(3.2/lens)
    // fall on opposite sides of a threshold (found by an exact binary64 search);
    // only the source association order gives the right level here.
    struct Straddle { std::uint32_t x, y, z, lens; };
    for (const Straddle c : {Straddle{0x443b0a4du, 0x40a3eb66u, 0xbf800000u, 0x3f4c4c3eu},
                             Straddle{0x44a92c78u, 0x41dfd388u, 0xc0a00000u, 0x3fb8c866u},
                             Straddle{0x45f995aeu, 0xc10cad70u, 0x41100000u, 0x41084e78u},
                             Straddle{0x4576143au, 0xc279943au, 0x41a80000u, 0x40214535u},
                             Straddle{0x46e767fau, 0x42a06018u, 0xc2000000u, 0x4197a783u},
                             Straddle{0x468d2703u, 0xc3354e06u, 0x42040000u, 0x413902e2u},
                             Straddle{0x46c26d99u, 0xc3b26d99u, 0x42c00000u, 0x40fed740u},
                             Straddle{0x468e4728u, 0x4472dc6cu, 0xc35f0000u, 0x40ba7c90u},
                             Straddle{0x457e6c01u, 0xc25fec01u, 0x41a80000u, 0x3fa6bce9u}})
        check_detail(std::array<float, 3>{std::bit_cast<float>(c.x), std::bit_cast<float>(c.y), std::bit_cast<float>(c.z)},
                     std::array<float, 3>{}, std::array<float, 3>{1.0f, std::bit_cast<float>(0x35800000u), std::bit_cast<float>(0x29800000u)},
                     std::bit_cast<float>(c.lens), 50u);
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 40000; ++n) {
            check_detail(floats<3>(in, family), floats<3>(in, family), floats<3>(in, family), in.draw(family),
                         quality_values[in.next() % quality_values.size()]);
            // 41C44C: 80-byte pose image, four 16-byte inputs.
            const auto position = floats<4>(in, family), forward = floats<4>(in, family);
            const auto normal = floats<4>(in, family), scale = floats<4>(in, family);
            const std::array<const void *, 4> inputs{position.data(), forward.data(), normal.data(), scale.data()};
            const auto sentinel = floats<20>(in, family);
            auto ours = sentinel, reference = sentinel;
            px::vehicle_shadow_pose_41c44c(ours.data(), inputs.data());
            shadow.run(address(reference.data()), address(inputs.data()));
            tally.compare_all_float(reference, ours, "shadow pose 41C44C");
#if defined(SGN_TEST_SOURCE_ASM)
            auto real = sentinel;
            sgn_source_vehicle_shadow_pose_41c44c(real.data(), inputs.data());
            tally.compare_all_float(real, ours, "shadow pose 41C44C native");
#endif
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
