#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_race_config_portable.cpp against
// src/source_race_config_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_vehicle_store_4349a2(const std::uint64_t *, float *);
extern "C" void sgn_source_config_engine_40a1d0(const float *, const float *, const float *, const float *, float *, float *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_race_config_portable_tests <src/source_race_config_x64.asm>");
    const auto store = AsmProcedure::load(argv[1], "sgn_source_vehicle_store_4349a2"), engine = AsmProcedure::load(argv[1], "sgn_source_config_engine_40a1d0");
    Inputs in{0x40a1d04349a2ull};
    Tally tally;
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 60000; ++n) {
            const auto r = in.next();
            const std::uint64_t value = r % 2 ? in.next() : std::bit_cast<std::uint64_t>(double(in.draw(family))) + (r >> 8) % 5 - 2;
            std::array<float, 1> ours{in.draw(Family::finite_bits)}, reference = ours;
            px::vehicle_store_4349a2(&value, ours.data());
            store.run(address(&value), address(reference.data()));
            tally.compare_all_float(reference, ours, "vehicle store 4349A2");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 1> real{};
            sgn_source_vehicle_store_4349a2(&value, real.data());
            tally.compare_all_float(real, ours, "vehicle store native");
#endif
        }
        // 40A1D0 directed: scale -0 and a power so small that its binary32 is +0, so the
        // comparison with the stored binary32 (+0 > -0 is false) decides the sign of the zero.
        {
            std::array<float, 128> curve{};
            curve.fill(1e-30f);
            const float max_rpm = 1e-30f, limit = 1.0f, max_torque = 3.0f;
            std::array<float, 129> ours{}, reference{};
            std::array<float, 1> so{-0.0f}, sr{-0.0f};
            px::config_engine_40a1d0(&max_rpm, &limit, &max_torque, curve.data(), ours.data(), so.data());
            engine.run({address(&max_rpm), address(&limit), address(&max_torque), address(curve.data()), address(reference.data()), address(sr.data())});
            tally.compare_all_float(reference, ours, "engine curve, -0 scale");
            tally.compare_all_float(sr, so, "engine scale, -0 scale");
        }
        // 40A1D0: realistic curves (positive, rising then falling) and family-drawn ones.
        for (unsigned n = 0; n < 1500; ++n) {
            std::array<float, 128> curve{};
            if (n % 2) in.fill(curve, family);
            else for (unsigned i = 0; i < 128; ++i) curve[i] = 100.0f + 50.0f * float(i % 64) / 64.0f + float(in.next() % 1000) / 100.0f;
            const float max_rpm = n % 3 ? in.draw(family) : 8000.0f, limit = n % 3 ? in.draw(family) : float(in.next() % 9000);
            const float max_torque = in.draw(family), scale0 = n % 4 ? in.draw(family) : 0.0f;
            const auto out0 = [&] { std::array<float, 129> o{}; in.fill(o, Family::finite_bits); return o; }();
            auto ours = out0, reference = out0;
            std::array<float, 1> so{scale0}, sr{scale0};
            px::config_engine_40a1d0(&max_rpm, &limit, &max_torque, curve.data(), ours.data(), so.data());
            engine.run({address(&max_rpm), address(&limit), address(&max_torque), address(curve.data()), address(reference.data()), address(sr.data())});
            tally.compare_all_float(reference, ours, "engine curve 40A1D0");
            tally.compare_all_float(sr, so, "engine scale 40A1D0");
#if defined(SGN_TEST_SOURCE_ASM)
            auto real = out0;
            std::array<float, 1> sn{scale0};
            sgn_source_config_engine_40a1d0(&max_rpm, &limit, &max_torque, curve.data(), real.data(), sn.data());
            tally.compare_all_float(real, ours, "engine curve native");
            tally.compare_all_float(sn, so, "engine scale native");
#endif
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
