#include "sgn/source_vehicle_update_dispatch_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_vehicle_update_dispatch_portable.cpp against src/source_vehicle_update_dispatch_x64.asm,
// run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64 with MASM
// (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_vehicle_clutch_40e470(const void *, void *, void *) noexcept;
extern "C" void sgn_source_vehicle_wheel_speed_406270(const void *, void *const *) noexcept;
extern "C" void sgn_source_vehicle_auxiliary_413330(void *, void *) noexcept;
extern "C" std::uint32_t sgn_source_vehicle_abs_compare(std::uint32_t, std::uint64_t) noexcept;
extern "C" std::uint32_t sgn_source_vehicle_ambience_418150(const void *) noexcept;
extern "C" void sgn_source_vehicle_pose_4181f5(void *, const void *const *) noexcept;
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
    if (argc != 2) throw std::runtime_error("usage: source_vehicle_update_dispatch_portable_tests <src/source_vehicle_update_dispatch_x64.asm>");
    const char *file = argv[1];
    const auto clutch = AsmProcedure::load(file, "sgn_source_vehicle_clutch_40e470");
    const auto wheel = AsmProcedure::load(file, "sgn_source_vehicle_wheel_speed_406270");
    const auto auxiliary = AsmProcedure::load(file, "sgn_source_vehicle_auxiliary_413330");
    const auto abs_compare = AsmProcedure::load(file, "sgn_source_vehicle_abs_compare");
    const auto ambience = AsmProcedure::load(file, "sgn_source_vehicle_ambience_418150");
    const auto pose = AsmProcedure::load(file, "sgn_source_vehicle_pose_4181f5");
    Inputs in{0x40e470418150ull};
    for (const auto bits : {0x3f000000u, 0x42700000u, 0x3f800000u, 0x3d088889u, 0x3f666666u, 0x428c0000u, 0x44000000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;
    const auto check_clutch = [&](float shift, float clutch_value, float throttle_value) {
        std::array<float, 3> ours{shift, clutch_value, throttle_value}, reference = ours;
        px::vehicle_clutch_40e470(&ours[0], &ours[1], &ours[2]);
        clutch.run(address(&reference[0]), address(&reference[1]), address(&reference[2]));
        tally.compare_all_float(reference, ours, "clutch 40E470");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<float, 3> real{shift, clutch_value, throttle_value};
        sgn_source_vehicle_clutch_40e470(&real[0], &real[1], &real[2]);
        tally.compare_all_float(real, ours, "clutch native");
#endif
    };
    const auto check_ambience = [&](float v) {
        const Word ours{px::vehicle_ambience_418150(&v)}, reference{static_cast<std::uint32_t>(ambience.run(address(&v)))};
        tally.compare(reference, ours, {}, "ambience 418150");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(Word{sgn_source_vehicle_ambience_418150(&v)}, ours, {}, "ambience native");
#endif
    };
    // Directed: clutch reaching exactly 1 (1/(1/60*60)+0 = 1), resting at 0.5, throttle at 0.
    for (const float c : {0.0f, 0.5f, std::nextafter(0.5f, 0.0f), 1.0f, std::nextafter(1.0f, 0.0f)})
        for (const float t : {0.0f, -0.0f, 1.0f, -1.0f})
            for (const float shift : {1.0f / 60.0f, 1.0f, 0.5f})
                check_clutch(shift, c, t);
    // Directed: products at the signed 64-bit limits and around integers.
    for (const float v : {0x1p54f, -0x1p54f, std::nextafter(0x1p54f, 0.0f), -std::nextafter(0x1p54f, 0.0f), 0x1p53f,
                          1.0f / 512.0f, -1.0f / 512.0f, std::nextafter(1.0f / 512.0f, 0.0f), 0.5f, -0.5f})
        check_ambience(v);
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 30000; ++n) {
            const auto c = floats<3>(in, family);
            check_clutch(c[0], c[1], c[2]);
            check_ambience(in.draw(family));
            { // 406270: speed and four separate wheel speeds.
                const float speed = in.draw(family);
                auto ours = floats<4>(in, family);
                auto reference = ours;
                std::array<void *, 4> o{&ours[0], &ours[1], &ours[2], &ours[3]}, r{&reference[0], &reference[1], &reference[2], &reference[3]};
                px::vehicle_wheel_speed_406270(&speed, o.data());
                wheel.run(address(&speed), address(r.data()));
                tally.compare_all_float(reference, ours, "wheel speed 406270");
            }
            { // 413330: displacement and velocity, four passes.
                const auto start = floats<8>(in, family);
                auto ours = start, reference = start;
                px::vehicle_auxiliary_413330(&ours[0], &ours[4]);
                auxiliary.run(address(&reference[0]), address(&reference[4]));
                tally.compare_all_float(reference, ours, "auxiliary 413330");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = start;
                sgn_source_vehicle_auxiliary_413330(&real[0], &real[4]);
                tally.compare_all_float(real, ours, "auxiliary native");
#endif
            }
            { // Raw abs comparison: binary32 against binary64.
                const float a = in.draw(family);
                const double b = n % 4 == 0 ? std::fabs(double(a)) : double(in.draw(family)) * (1.0 + 0x1p-40);
                const auto a_bits = std::bit_cast<std::uint32_t>(a);
                const auto b_bits = std::bit_cast<std::uint64_t>(b);
                const Word ours{px::vehicle_abs_compare(a_bits, b_bits)}, reference{static_cast<std::uint32_t>(abs_compare.run(a_bits, b_bits))};
                tally.compare(reference, ours, {}, "abs compare");
#if defined(SGN_TEST_SOURCE_ASM)
                tally.compare(Word{sgn_source_vehicle_abs_compare(a_bits, b_bits)}, ours, {}, "abs compare native");
#endif
            }
            { // 4181F5: 80-byte pose, five input pointers.
                const auto position = floats<4>(in, family), up = floats<4>(in, family), basis_z = floats<4>(in, family);
                const auto basis_y_w = floats<1>(in, family), offset = floats<1>(in, family);
                const std::array<const void *, 5> inputs{position.data(), up.data(), basis_z.data(), basis_y_w.data(), offset.data()};
                const auto sentinel = floats<20>(in, family);
                auto ours = sentinel, reference = sentinel;
                px::vehicle_pose_4181f5(ours.data(), inputs.data());
                pose.run(address(reference.data()), address(inputs.data()));
                tally.compare_all_float(reference, ours, "pose 4181F5");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                sgn_source_vehicle_pose_4181f5(real.data(), inputs.data());
                tally.compare_all_float(real, ours, "pose native");
#endif
            }
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
