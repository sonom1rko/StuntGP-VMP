#include "sgn/source_impact_particle_update_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_impact_particle_update_portable.cpp against src/source_impact_particle_update_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64 with MASM
// (SGN_TEST_SOURCE_ASM), also against the real assembly (procedure by procedure, raw memory).
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_impact_move_415f5a(void *, const void *) noexcept;
extern "C" void sgn_source_impact_gravity_401d70(void *, const void *) noexcept;
extern "C" void sgn_source_impact_decay_415f82(void *, const float *) noexcept;
extern "C" void sgn_source_impact_jitter_415fa5(void *, std::uint32_t *) noexcept;
extern "C" void sgn_source_impact_length_415ebd(const void *, const std::uint32_t *, std::uint32_t *, float *) noexcept;
extern "C" void sgn_source_impact_reflect_421c30(void *, const void *) noexcept;
extern "C" std::uint32_t sgn_source_impact_project_41e410(const void *, void *, const void *) noexcept;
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
    if (argc != 2) throw std::runtime_error("usage: source_impact_particle_update_portable_tests <src/source_impact_particle_update_x64.asm>");
    const char *file = argv[1];
    const auto move = AsmProcedure::load(file, "sgn_source_impact_move_415f5a");
    const auto gravity = AsmProcedure::load(file, "sgn_source_impact_gravity_401d70");
    const auto decay = AsmProcedure::load(file, "sgn_source_impact_decay_415f82");
    const auto jitter = AsmProcedure::load(file, "sgn_source_impact_jitter_415fa5");
    const auto length = AsmProcedure::load(file, "sgn_source_impact_length_415ebd");
    const auto reflect = AsmProcedure::load(file, "sgn_source_impact_reflect_421c30");
    const auto project = AsmProcedure::load(file, "sgn_source_impact_project_41e410");
    Inputs in{0x41e410415fa5ull};
    for (const auto bits : {0x3f800000u, 0x40000000u, 0x40400000u, 0x46d9038eu, 0x38000100u, 0x42000000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;
    const auto check_gravity = [&](const std::array<float, 4> &velocity, const std::array<float, 3> &g) {
        auto ours = velocity, reference = velocity;
        px::impact_gravity_401d70(ours.data(), g.data());
        gravity.run(address(reference.data()), address(g.data()));
        tally.compare_all_float(reference, ours, "gravity 401D70");
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = velocity;
        sgn_source_impact_gravity_401d70(real.data(), g.data());
        tally.compare_all_float(real, ours, "gravity native");
#endif
    };
    const auto check_project = [&](const std::array<float, 4> &position, const std::array<float, 16> &world_view,
                                   const std::array<float, 16> &projection, const std::array<float, 8> &viewport, float near_plane) {
        const std::array<const void *, 4> owners{world_view.data(), projection.data(), viewport.data(), &near_plane};
        std::array<float, 4> ours{}, reference{};
        ours[3] = reference[3] = std::bit_cast<float>(0xa5a5a5a5u);
        ours[0] = ours[1] = ours[2] = reference[0] = reference[1] = reference[2] = std::bit_cast<float>(0x5a5a5a5au);
        const Word r_ours{px::impact_project_41e410(position.data(), ours.data(),
                                                    reinterpret_cast<const sgn::retail::detail::SourceImpactProjectionOwners *>(owners.data()))};
        const Word r_ref{static_cast<std::uint32_t>(project.run(address(position.data()), address(reference.data()), address(owners.data())))};
        tally.compare_all_float(reference, ours, "project 41E410");
        tally.compare(r_ref, r_ours, {}, "project result");
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = reference;
        real.fill(std::bit_cast<float>(0x5a5a5a5au));
        real[3] = std::bit_cast<float>(0xa5a5a5a5u);
        const Word r_real{sgn_source_impact_project_41e410(position.data(), real.data(), owners.data())};
        tally.compare_all_float(real, ours, "project native");
        tally.compare(r_real, r_ours, {}, "project native result");
#endif
    };
    // Directed: squared speed exactly at the gravity limit's float value is impossible (non-square),
    // so speed just below/above sqrt(limit); depth exactly at the near plane.
    const double limit = std::bit_cast<float>(0x46d9038eu);
    for (const float vx : {static_cast<float>(std::sqrt(limit)), std::nextafter(static_cast<float>(std::sqrt(limit)), 0.0f),
                           std::nextafter(static_cast<float>(std::sqrt(limit)), 1e9f)})
        check_gravity({vx, 0, 0, 7}, {0.5f, -9.8f, 0.25f});
    // Directed: (X*X + Y*Y) + Z*Z rounds exactly to the limit (exact sums cannot reach it:
    // 7111111 * 2^-8 is not a sum of three squares), so only "greater" skips the gravity.
    for (const std::uint32_t z : {0x37fa28f0u, 0x37fa28efu, 0x37fa28f1u})
        check_gravity({std::bit_cast<float>(0x4326aaaau), std::bit_cast<float>(0x3d5eb9fcu), std::bit_cast<float>(z), 7},
                      {0.5f, -9.8f, 0.25f});
    {
        std::array<float, 16> identity{};
        identity[0] = identity[5] = identity[10] = identity[15] = 1;
        std::array<float, 8> viewport{0, 0, 0, 0, 320, 240, 320, 240};
        for (const float z : {1.0f, std::nextafter(1.0f, 0.0f), std::nextafter(1.0f, 2.0f), 0.0f, -0.0f})
            for (const float near_plane : {1.0f, 0.0f, -0.0f})
                check_project({0.5f, -0.25f, z, 1}, identity, identity, viewport, near_plane);
    }
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 20000; ++n) {
            { // 415F5A, 415F82
                const auto start = floats<8>(in, family);
                auto ours = start, reference = start;
                px::impact_move_415f5a(&ours[0], &ours[4]);
                move.run(address(&reference[0]), address(&reference[4]));
                tally.compare_all_float(reference, ours, "move 415F5A");
                const float d = in.draw(family);
                px::impact_decay_415f82(&ours[4], &d);
                decay.run(address(&reference[4]), address(&d));
                tally.compare_all_float(reference, ours, "decay 415F82");
            }
            {
                const auto v = floats<4>(in, family);
                const auto g = floats<3>(in, family);
                check_gravity(v, g);
            }
            { // 415FA5: particle image (0x440 bytes) and the shared generator word.
                std::array<float, 0x110> particle{};
                in.fill(std::span(particle).subspan(0, 12), family);
                particle[0x438 / 4] = in.draw(family);
                auto ours = particle, reference = particle;
                std::array<std::uint32_t, 1> seed_ours{static_cast<std::uint32_t>(in.next())}, seed_ref = seed_ours;
                const auto seed = seed_ours;
                px::impact_jitter_415fa5(ours.data(), seed_ours.data());
                jitter.run(address(reference.data()), address(seed_ref.data()));
                tally.compare_all_float(reference, ours, "jitter particle");
                tally.compare(seed_ref, seed_ours, {}, "jitter generator");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = particle;
                auto seed_real = seed;
                sgn_source_impact_jitter_415fa5(real.data(), seed_real.data());
                tally.compare_all_float(real, ours, "jitter native");
                tally.compare(seed_real, seed_ours, {}, "jitter generator native");
#else
                (void)seed;
#endif
            }
            { // 415EBD
                const auto motion = floats<3>(in, family);
                const Word w{static_cast<std::uint32_t>(in.next())};
                std::array<std::uint32_t, 2> ours{static_cast<std::uint32_t>(in.next()), 0}, reference = ours;
                px::impact_length_415ebd(motion.data(), w.data(), &ours[0], reinterpret_cast<float *>(&ours[1]));
                length.run(address(motion.data()), address(w.data()), address(&reference[0]), address(&reference[1]));
                tally.compare(reference, ours, {1}, "length 415EBD");
            }
            { // 421C30
                const auto normal = floats<4>(in, family);
                const auto start = floats<4>(in, family);
                auto ours = start, reference = start;
                px::impact_reflect_421c30(ours.data(), normal.data());
                reflect.run(address(reference.data()), address(normal.data()));
                tally.compare_all_float(reference, ours, "reflect 421C30");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_source_impact_reflect_421c30(real.data(), normal.data());
                tally.compare_all_float(real, ours, "reflect native");
#endif
            }
            check_project(floats<4>(in, family), floats<16>(in, family), floats<16>(in, family), floats<8>(in, family), in.draw(family));
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
