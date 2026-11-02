#include "sgn/detail/world_vertex_kernels.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): the plain C++ world leaves of
// include/sgn/detail/world_vertex_kernels.hpp (perf_world R19, the default build
// on every platform) against the x87 sources they replaced, which stay as the
// SGN_WORLD_X87_REFERENCE reference: src/source_part_vertices_x64.asm,
// src/source_track_vertices_x64.asm and the dot/ftol/point leaves of
// src/source_world_lighting_x64.asm, run by tests/support/x87_asm_interpreter.hpp.
// Usage: world_vertex_kernels_x87_tests <part .asm> <track .asm> <lighting .asm>
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace k = sgn::retail::detail;
    if (argc != 4) throw std::runtime_error("usage: world_vertex_kernels_x87_tests <part.asm> <track.asm> <lighting.asm>");
    const auto part_clipped = AsmProcedure::load(argv[1], "sgn_source_part_vertex_clipped_429544");
    const auto part_inside = AsmProcedure::load(argv[1], "sgn_source_part_vertex_inside_429673");
    const auto track_inside = AsmProcedure::load(argv[2], "sgn_track_vertex_inside_42979a");
    const auto track_clipped = AsmProcedure::load(argv[2], "sgn_track_vertex_clipped_4298f1");
    const auto light_dot = AsmProcedure::load(argv[3], "sgn_source_model_light_dot");
    const auto light_ftol = AsmProcedure::load(argv[3], "sgn_source_model_light_ftol");
    const auto light_point = AsmProcedure::load(argv[3], "sgn_source_model_light_point");
    Inputs inputs{0x42979a4298f1ull};
    Tally tally;
    using Image = std::array<std::uint32_t, 8>;
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 40000; ++n) {
            std::array<float, 16> m{};
            std::array<float, 3> xyz{};
            std::array<float, 5> values{};
            inputs.fill(m, family); inputs.fill(xyz, family); inputs.fill(values, family);
            const k::WorldVertexProjection p{values[0], values[1], values[2], values[3], values[4]};
            const auto stamp = static_cast<std::uint32_t>(inputs.next());
            std::array<std::uint32_t, 6> track_values{};
            std::memcpy(track_values.data(), values.data(), 20);
            track_values[5] = stamp;
            Image sentinel{};
            for (auto &w : sentinel) w = static_cast<std::uint32_t>(inputs.next());
            auto check = [&](auto kernel, const AsmProcedure &procedure, const void *asm_values, const char *name) {
                Image ours = sentinel, reference = sentinel;
                kernel(ours.data());
                procedure.run(address(m.data()), address(xyz.data()), address(asm_values), address(reference.data()));
                tally.compare(reference, ours, {0, 1, 2, 7}, name);
            };
            check([&](void *o) { k::world_part_vertex_clipped_429544(m.data(), xyz.data(), p, o); }, part_clipped, values.data(), "part clipped 429544");
            check([&](void *o) { k::world_part_vertex_inside_429673(m.data(), xyz.data(), p, o); }, part_inside, values.data(), "part inside 429673");
            check([&](void *o) { k::world_track_vertex_inside_42979a(m.data(), xyz.data(), p, o); }, track_inside, track_values.data(), "track inside 42979A");
            check([&](void *o) { k::world_track_vertex_clipped_4298f1(m.data(), xyz.data(), p, stamp, o); }, track_clipped, track_values.data(), "track clipped 4298F1");

            // Lighting leaves return raw DWORDs (binary32 bits or the low FTOL DWORD).
            std::array<float, 16> light{}, other{};
            inputs.fill(light, family); inputs.fill(other, family);
            const auto specular = static_cast<std::uint32_t>(inputs.next() % 2);
            const std::array<std::uint32_t, 1> dot_ours{k::world_light_dot(light.data(), other.data())};
            const std::array<std::uint32_t, 1> dot_ref{static_cast<std::uint32_t>(
                light_dot.run(address(light.data()), address(other.data()), specular))};
            tally.compare(dot_ref, dot_ours, {0}, "light dot");
            const auto bits = std::bit_cast<std::uint32_t>(light[n % 16]);
            const std::array<std::uint32_t, 1> ftol_ours{k::world_light_ftol(bits)};
            const std::array<std::uint32_t, 1> ftol_ref{static_cast<std::uint32_t>(light_ftol.run(bits))};
            tally.compare(ftol_ref, ftol_ours, {}, "light ftol");
            const std::array<std::uint32_t, 1> point_ours{k::world_light_point(light.data(), other.data())};
            const std::array<std::uint32_t, 1> point_ref{static_cast<std::uint32_t>(
                light_point.run(address(light.data()), address(other.data())))};
            tally.compare(point_ref, point_ours, {}, "light point");
        }
    }
    tally.report(false);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
