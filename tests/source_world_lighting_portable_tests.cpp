#include "sgn/source_world_lighting_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_world_lighting_portable.cpp against src/source_world_lighting_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64 with
// MASM (SGN_TEST_SOURCE_ASM), also against the real assembly. Each call compares
// the whole memory image it may touch plus its return value; integer selectors
// (light kind, +50h state, forced fade) are drawn so that every branch runs.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_light_fade_42d88f(void *, std::uint32_t) noexcept;
extern "C" std::uint32_t sgn_source_light_visibility_42d9e7(void *, const void *const *) noexcept;
extern "C" void sgn_source_light_rotation_44fb00(const float *, float *) noexcept;
extern "C" void sgn_source_light_rotate_44eb8f(float *, const float *) noexcept;
extern "C" void sgn_source_model_light_basis_44efd0(float *, const float *, const float *) noexcept;
extern "C" void sgn_source_model_light_camera_42b406(const float *, float *) noexcept;
extern "C" void sgn_source_model_light_position_42b462(const void *, const void *, float *, std::uint32_t *) noexcept;
extern "C" void sgn_source_model_light_record_42b499(void *, void *, const float *, const float *, std::uint32_t *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

namespace {
using namespace sgn::test::x87;
namespace px = sgn::retail::portable_x87;
template <std::size_t N> using Words = std::array<std::uint32_t, N>;
template <std::size_t N> Words<N> random_floats(Inputs &in, Family family) {
    Words<N> w{};
    for (auto &v : w) v = std::bit_cast<std::uint32_t>(in.draw(family));
    return w;
}
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_world_lighting_portable_tests <src/source_world_lighting_x64.asm>");
    const auto visibility = AsmProcedure::load(argv[1], "sgn_source_light_visibility_42d9e7");
    const auto rotation = AsmProcedure::load(argv[1], "sgn_source_light_rotation_44fb00");
    const auto rotate = AsmProcedure::load(argv[1], "sgn_source_light_rotate_44eb8f");
    const auto basis = AsmProcedure::load(argv[1], "sgn_source_model_light_basis_44efd0");
    const auto camera = AsmProcedure::load(argv[1], "sgn_source_model_light_camera_42b406");
    const auto position = AsmProcedure::load(argv[1], "sgn_source_model_light_position_42b462");
    const auto record = AsmProcedure::load(argv[1], "sgn_source_model_light_record_42b499");
    const auto fade = AsmProcedure::load(argv[1], "sgn_source_light_fade_42d88f");
    Inputs in{0x42d9e744fb00ull};
    // Branch constants of this file (.const) and the values that reach them after one operation.
    for (const auto bits : {0x3f800000u, 0x43fa0000u, 0x459c4000u, 0x3e4ccccdu, 0xbe4ccccdu, 0x40400000u, 0x3bf5c28fu, 0x3d4ccccdu})
        in.add_boundary(std::bit_cast<float>(bits));
    in.add_boundary(static_cast<float>(1.0 - double(std::bit_cast<float>(0x3bf5c28fu)))); // blend reaching 1
    in.add_boundary(std::bit_cast<float>(0x3d4ccccdu));                                     // blend reaching 0
    Tally tally;
    const auto check_visibility = [&](const Words<36> &light, const std::array<const void *, 5> &bundle, const char *what) {
        auto ours = light, reference = light;
        const Words<1> r_ours{px::light_visibility_42d9e7(ours.data(), bundle.data())};
        const Words<1> r_ref{static_cast<std::uint32_t>(visibility.run(address(reference.data()), address(bundle.data())))};
        tally.compare_all_float(reference, ours, what);
        tally.compare(r_ref, r_ours, {}, what);
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = light;
        const Words<1> r_real{sgn_source_light_visibility_42d9e7(real.data(), bundle.data())};
        tally.compare_all_float(real, ours, what);
        tally.compare(r_real, r_ours, {}, what);
#endif
    };
    // Directed equalities: a light-to-plane dot exactly equal to the radius, far, near
    // or the 5000 directional limit, where only the comparison direction decides.
    {
        const auto f = [](float v) { return std::bit_cast<std::uint32_t>(v); };
        const Words<3> camera{};
        for (const std::uint32_t kind : {0u, 1u})
            for (const float strength : {0.5f, 1.0f, 2.0f})
                for (const float distance : {500.0f, 1000.0f, 5000.0f, 4999.0f, 5001.0f})
                    for (const float far : {distance, std::nextafter(distance, 0.0f), 1e9f})
                        for (const float near : {distance, std::nextafter(distance, 1e9f), -1e9f})
                            for (const unsigned facing : {0u, 1u}) {
                                Words<36> light{};
                                light[1] = kind;
                                light[2] = f(strength);
                                light[4] = f(distance); // +10h: relative X becomes distance - 0
                                light[0x50 / 4] = 3;
                                const Words<3> forward{facing ? f(1.0f) : 0u, 0, 0};
                                Words<16> planes{};
                                planes[0] = f(1.0f); // first plane dot = distance
                                const Words<2> far_near{f(far), f(near)};
                                check_visibility(light, {camera.data(), forward.data(), planes.data(), &far_near[0], &far_near[1]},
                                                 "visibility directed equality");
                            }
    }
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 20000; ++n) {
            { // 42D9E7: light image 0x90 bytes, pointer bundle camera/forward/planes/far/near.
                auto light = random_floats<36>(in, family);
                light[1] = std::array<std::uint32_t, 3>{0, 1, static_cast<std::uint32_t>(in.next())}[in.next() % 3];
                light[0x50 / 4] = in.next() % 2 ? 3u : static_cast<std::uint32_t>(in.next() % 5);
                const auto cam = random_floats<3>(in, family), forward = random_floats<3>(in, family);
                const auto planes = random_floats<16>(in, family);
                const auto far_near = random_floats<2>(in, family);
                const std::array<const void *, 5> bundle{cam.data(), forward.data(), planes.data(), &far_near[0], &far_near[1]};
                check_visibility(light, bundle, "visibility");
            }
            { // 44FB00 and 44EB8F.
                const auto samples = random_floats<6>(in, family);
                const auto sentinel = random_floats<16>(in, family);
                auto ours = sentinel, reference = sentinel;
                px::light_rotation_44fb00(reinterpret_cast<const float *>(samples.data()), reinterpret_cast<float *>(ours.data()));
                rotation.run(address(samples.data()), address(reference.data()));
                tally.compare_all_float(reference, ours, "rotation 44FB00");
                const auto direction = random_floats<4>(in, family);
                auto d_ours = direction, d_ref = direction;
                px::light_rotate_44eb8f(reinterpret_cast<float *>(d_ours.data()), reinterpret_cast<const float *>(ours.data()));
                rotate.run(address(d_ref.data()), address(ours.data()));
                tally.compare_all_float(d_ref, d_ours, "rotate 44EB8F");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                sgn_source_light_rotation_44fb00(reinterpret_cast<const float *>(samples.data()), reinterpret_cast<float *>(real.data()));
                tally.compare_all_float(real, ours, "rotation native");
                auto d_real = direction;
                sgn_source_light_rotate_44eb8f(reinterpret_cast<float *>(d_real.data()), reinterpret_cast<const float *>(ours.data()));
                tally.compare_all_float(d_real, d_ours, "rotate native");
#endif
            }
            { // 44EFD0, 42B406, 42B462.
                const auto outer = random_floats<12>(in, family), part = random_floats<12>(in, family);
                const auto sentinel = random_floats<12>(in, family);
                auto ours = sentinel, reference = sentinel;
                px::model_light_basis_44efd0(reinterpret_cast<float *>(ours.data()), reinterpret_cast<const float *>(outer.data()),
                                             reinterpret_cast<const float *>(part.data()));
                basis.run(address(reference.data()), address(outer.data()), address(part.data()));
                tally.compare_all_float(reference, ours, "basis 44EFD0");
                auto c_ours = sentinel, c_ref = sentinel;
                px::model_light_camera_42b406(reinterpret_cast<const float *>(outer.data()), reinterpret_cast<float *>(c_ours.data()));
                camera.run(address(outer.data()), address(c_ref.data()));
                tally.compare_all_float(c_ref, c_ours, "camera 42B406");
                auto p_ours = sentinel, p_ref = sentinel;
                Words<1> o_ours{static_cast<std::uint32_t>(in.next())}, o_ref = o_ours;
                px::model_light_position_42b462(part.data(), outer.data(), reinterpret_cast<float *>(p_ours.data()), o_ours.data());
                position.run(address(part.data()), address(outer.data()), address(p_ref.data()), address(o_ref.data()));
                tally.compare_all_float(p_ref, p_ours, "position 42B462");
                tally.compare(o_ref, o_ours, {}, "position offset");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel, c_real = sentinel, p_real = sentinel;
                Words<1> o_real = o_ref;
                sgn_source_model_light_basis_44efd0(reinterpret_cast<float *>(real.data()), reinterpret_cast<const float *>(outer.data()),
                                                    reinterpret_cast<const float *>(part.data()));
                tally.compare_all_float(real, ours, "basis native");
                sgn_source_model_light_camera_42b406(reinterpret_cast<const float *>(outer.data()), reinterpret_cast<float *>(c_real.data()));
                tally.compare_all_float(c_real, c_ours, "camera native");
                sgn_source_model_light_position_42b462(part.data(), outer.data(), reinterpret_cast<float *>(p_real.data()), o_real.data());
                tally.compare_all_float(p_real, p_ours, "position native");
                tally.compare(o_real, o_ours, {}, "position offset native");
#endif
            }
            { // 42B499: light, prepared (36 bytes), rotation, camera+position, stack argument counter.
                const auto light = random_floats<16>(in, family);
                const auto prepared = random_floats<9>(in, family);
                const auto rot = random_floats<12>(in, family);
                const auto cam_pos = random_floats<6>(in, family);
                const Words<1> counter{static_cast<std::uint32_t>(in.next())};
                auto l_ours = light, l_ref = light;
                auto p_ours = prepared, p_ref = prepared;
                auto c_ours = counter, c_ref = counter;
                px::model_light_record_42b499(l_ours.data(), p_ours.data(), reinterpret_cast<const float *>(rot.data()),
                                              reinterpret_cast<const float *>(cam_pos.data()), c_ours.data());
                record.run({address(l_ref.data()), address(p_ref.data()), address(rot.data()), address(cam_pos.data()), address(c_ref.data())});
                tally.compare_all_float(l_ref, l_ours, "record light");
                tally.compare_all_float(p_ref, p_ours, "record prepared");
                tally.compare(c_ref, c_ours, {}, "record counter");
#if defined(SGN_TEST_SOURCE_ASM)
                auto l_real = light;
                auto p_real = prepared;
                auto c_real = counter;
                sgn_source_model_light_record_42b499(l_real.data(), p_real.data(), reinterpret_cast<const float *>(rot.data()),
                                                     reinterpret_cast<const float *>(cam_pos.data()), c_real.data());
                tally.compare_all_float(l_real, l_ours, "record light native");
                tally.compare_all_float(p_real, p_ours, "record prepared native");
                tally.compare(c_real, c_ours, {}, "record counter native");
#endif
            }
            { // 42D88F: three float fields and a forced flag.
                auto fields = random_floats<4>(in, family);
                const std::uint32_t forced = in.next() % 4 == 0 ? static_cast<std::uint32_t>(in.next() | 1) : 0;
                auto ours = fields, reference = fields;
                const Words<1> r_ours{px::light_fade_42d88f(ours.data(), forced)};
                const Words<1> r_ref{static_cast<std::uint32_t>(fade.run(address(reference.data()), forced))};
                tally.compare_all_float(reference, ours, "fade fields");
                tally.compare(r_ref, r_ours, {0}, "fade result");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = fields;
                const Words<1> r_real{sgn_source_light_fade_42d88f(real.data(), forced)};
                tally.compare_all_float(real, ours, "fade native fields");
                tally.compare(r_real, r_ours, {0}, "fade native result");
#endif
            }
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
