#include "sgn/source_race_scene_small_children_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_race_scene_small_children_portable.cpp against src/source_race_scene_small_children_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64 with MASM
// (SGN_TEST_SOURCE_ASM), also against the real assembly. Captured status words are compared
// whole against the interpreter (empty x87 state on entry); against the real FPU only the
// control word and TOP, since condition codes and sticky flags left by earlier code are not modelled.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_scene_ambient_4468b4(const std::uint32_t *, sgn::retail::RetailAmbientLight *);
extern "C" void sgn_scene_pow_capture64(sgn::retail::SourceScenePowerArguments *, const std::uint64_t *, const std::uint64_t *);
extern "C" void sgn_scene_pow_capture32(sgn::retail::SourceScenePowerArguments *, const std::uint64_t *, const float *);
extern "C" void sgn_scene_pow_reciprocal(const sgn::retail::SourceSceneExtended80 *, float *);
extern "C" void sgn_scene_pow_raster(const sgn::retail::SourceSceneExtended80 *, const float *, std::uint32_t *, std::uint64_t *);
extern "C" void sgn_scene_pow_curve_first(const sgn::retail::SourceSceneExtended80 *, const float *, float *, std::uint64_t *);
extern "C" void sgn_scene_pow_curve_second(const sgn::retail::SourceSceneExtended80 *, const float *, float *, std::uint64_t *);
#include "sgn/retail_lighting.hpp"
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

namespace {
using namespace sgn::test::x87;
namespace px = sgn::retail::portable_x87;
using sgn::retail::SourceSceneExtended80;
using sgn::retail::SourceScenePowerArguments;
using Image24 = std::array<std::uint8_t, 24>;
// A binary64 value: a binary32 of the family, or (one case in four) a random finite binary64 pattern.
double value(Inputs &in, Family family) {
    if (in.next() % 4 == 0) {
        for (;;) {
            const auto d = std::bit_cast<double>(in.next());
            if (std::isfinite(d)) return d;
        }
    }
    return in.draw(family);
}
SourceSceneExtended80 extended(double v) {
    SourceSceneExtended80 x{};
    sgn::retail::portable_x87::store_f80(&x, 0, v);
    return x;
}
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_race_scene_small_children_portable_tests <src/source_race_scene_small_children_x64.asm>");
    const char *file = argv[1];
    const auto ambient = AsmProcedure::load(file, "sgn_scene_ambient_4468b4");
    const auto capture64 = AsmProcedure::load(file, "sgn_scene_pow_capture64");
    const auto capture32 = AsmProcedure::load(file, "sgn_scene_pow_capture32");
    const auto reciprocal = AsmProcedure::load(file, "sgn_scene_pow_reciprocal");
    const auto raster = AsmProcedure::load(file, "sgn_scene_pow_raster");
    const auto curve_first = AsmProcedure::load(file, "sgn_scene_pow_curve_first");
    const auto curve_second = AsmProcedure::load(file, "sgn_scene_pow_curve_second");
    Inputs in{0x4468b4422473ull};
    for (const auto bits : {0x3b808081u, 0x477f0000u, 0x45000000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;
    const auto raster_case = [&](double v, float rec, std::uint64_t iteration_bits) {
        const auto x = extended(v);
        std::array<std::uint32_t, 3> ours{0xa5a5a5a5u, 0, 0}, reference = ours; // target, iteration (2 words)
        std::memcpy(&ours[1], &iteration_bits, 8);
        std::memcpy(&reference[1], &iteration_bits, 8);
        px::scene_pow_raster(&x, &rec, &ours[0], reinterpret_cast<std::uint64_t *>(&ours[1]));
        raster.run(address(&x), address(&rec), address(&reference[0]), address(&reference[1]));
        tally.compare(reference, ours, {}, "raster");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<std::uint32_t, 3> real{0xa5a5a5a5u, 0, 0};
        std::memcpy(&real[1], &iteration_bits, 8);
        sgn_scene_pow_raster(&x, &rec, &real[0], reinterpret_cast<std::uint64_t *>(&real[1]));
        tally.compare(real, ours, {}, "raster native");
#endif
    };
    // Directed: products exactly at, below and above both clamp limits (v*1*65280).
    for (const double limit : {2048.0 / 65280.0, 1.0})
        for (const double v : {limit, std::nextafter(limit, 0.0), std::nextafter(limit, 2.0)})
            raster_case(v, 1.0f, std::bit_cast<std::uint64_t>(1.0));
    // Directed: v*rec*65280 lands next to an integer, so only the source order (v*rec)*65280
    // truncates to the right value (rec*65280 is exact, found by a binary64 search).
    struct Straddle { std::uint64_t v; std::uint32_t rec; };
    for (const Straddle c : {Straddle{0x3fe295e4860a6cbeull, 0x3f6e8cb5u}, Straddle{0x3fb450bfa77fdcd6ull, 0x3fcb0751u},
                             Straddle{0x3fdd9deaafb70f38ull, 0x3fbd3225u}, Straddle{0x3fd4fc94bd3f341bull, 0x3fd7ae78u},
                             Straddle{0x3fe655ae2a8eed69ull, 0x3eefa540u}, Straddle{0x3fe648e5430ea0d8ull, 0x3f800186u}})
        raster_case(std::bit_cast<double>(c.v), std::bit_cast<float>(c.rec), std::bit_cast<std::uint64_t>(1.0));
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 40000; ++n) {
            { // 4468B4: four signed integers into the ambient light.
                std::array<std::uint32_t, 4> values{};
                for (auto &v : values) v = static_cast<std::uint32_t>(n % 3 == 0 ? in.next() : in.next() % 512);
                std::array<std::uint32_t, 10> initial{};
                for (auto &w : initial) w = static_cast<std::uint32_t>(in.next());
                auto ours = initial, reference = initial;
                px::scene_ambient_4468b4(values.data(), ours.data());
                ambient.run(address(values.data()), address(reference.data()));
                tally.compare(reference, ours, {0, 1, 2, 3}, "ambient 4468B4");
#if defined(SGN_TEST_SOURCE_ASM)
                sgn::retail::RetailAmbientLight light{};
                std::memcpy(&light, initial.data(), sizeof light);
                sgn_scene_ambient_4468b4(values.data(), &light);
                std::array<std::uint32_t, 10> real{};
                std::memcpy(real.data(), &light, sizeof light);
                tally.compare(real, ours, {0, 1, 2, 3}, "ambient native");
#endif
            }
            { // Captures: 24-byte argument image.
                const double base = value(in, family), exponent64 = value(in, family);
                const float exponent32 = in.draw(family);
                const auto base_bits = std::bit_cast<std::uint64_t>(base), exponent_bits = std::bit_cast<std::uint64_t>(exponent64);
                Image24 sentinel{};
                for (auto &b : sentinel) b = static_cast<std::uint8_t>(in.next());
                Image24 ours = sentinel, reference = sentinel;
                px::scene_pow_capture64(reinterpret_cast<SourceScenePowerArguments *>(ours.data()), &base_bits, &exponent_bits);
                capture64.run(address(reference.data()), address(&base_bits), address(&exponent_bits));
                tally.compare(reference, ours, {}, "capture64");
                ours = sentinel, reference = sentinel;
                px::scene_pow_capture32(reinterpret_cast<SourceScenePowerArguments *>(ours.data()), &base_bits, &exponent32);
                capture32.run(address(reference.data()), address(&base_bits), address(&exponent32));
                tally.compare(reference, ours, {}, "capture32");
#if defined(SGN_TEST_SOURCE_ASM)
                for (const bool wide : {true, false}) {
                    Image24 real = sentinel, mine = sentinel;
                    auto *r = reinterpret_cast<SourceScenePowerArguments *>(real.data());
                    auto *m = reinterpret_cast<SourceScenePowerArguments *>(mine.data());
                    if (wide) sgn_scene_pow_capture64(r, &base_bits, &exponent_bits), px::scene_pow_capture64(m, &base_bits, &exponent_bits);
                    else sgn_scene_pow_capture32(r, &base_bits, &exponent32), px::scene_pow_capture32(m, &base_bits, &exponent32);
                    r->status &= 0x3800; // TOP only
                    m->status &= 0x3800;
                    tally.compare(real, mine, {}, "capture native (control, TOP, operands)");
                }
#endif
            }
            { // Reciprocal and curves on a transported binary64 value.
                const double v = value(in, family);
                const float rec = in.draw(family);
                const auto x = extended(v);
                std::array<float, 1> r_ours{}, r_ref{};
                px::scene_pow_reciprocal(&x, r_ours.data());
                reciprocal.run(address(&x), address(r_ref.data()));
                tally.compare(r_ref, r_ours, {0}, "reciprocal");
                const auto iteration_bits = std::bit_cast<std::uint64_t>(double(in.next() % 300));
                for (const auto *procedure : {&curve_first, &curve_second}) {
                    std::array<std::uint32_t, 3> ours{0x5a5a5a5au, 0, 0}, reference = ours;
                    std::memcpy(&ours[1], &iteration_bits, 8);
                    std::memcpy(&reference[1], &iteration_bits, 8);
                    px::scene_pow_curve(&x, &rec, reinterpret_cast<float *>(&ours[0]), reinterpret_cast<std::uint64_t *>(&ours[1]));
                    procedure->run(address(&x), address(&rec), address(&reference[0]), address(&reference[1]));
                    tally.compare(reference, ours, {0}, "curve");
                }
                raster_case(v, rec, iteration_bits);
#if defined(SGN_TEST_SOURCE_ASM)
                std::array<float, 1> r_real{};
                sgn_scene_pow_reciprocal(&x, r_real.data());
                tally.compare(r_real, r_ours, {0}, "reciprocal native");
#endif
            }
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
