#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_cold_vehicle_state_portable.cpp against
// src/source_cold_vehicle_state_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_cold_template_40a3e9(const void *, void *const *, const void *, std::uint32_t) noexcept;
extern "C" void sgn_cold_torque_40a160(float *) noexcept;
extern "C" void sgn_cold_turbo_40a71b(float *) noexcept;
extern "C" void sgn_cold_launch_40a78b(const float *, float *) noexcept;
extern "C" void sgn_cold_friction_40a82d(float *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_cold_vehicle_state_portable_tests <src/source_cold_vehicle_state_x64.asm>");
    const auto load = [&](const char *name) { return AsmProcedure::load(argv[1], name); };
    const auto templ = load("sgn_cold_template_40a3e9"), torque = load("sgn_cold_torque_40a160"), turbo = load("sgn_cold_turbo_40a71b"),
               launch = load("sgn_cold_launch_40a78b"), friction = load("sgn_cold_friction_40a82d");
    Inputs in{0x40a3e940a160ull};
    Tally tally;
    // Tables without inputs: torque (128 words, the total goes negative), turbo, friction.
    for (const auto &[procedure, ours_fn, what] : std::initializer_list<std::tuple<const AsmProcedure *, void (*)(float *) noexcept, const char *>>{
             {&torque, px::cold_torque_40a160, "torque 40A160"}, {&turbo, px::cold_turbo_40a71b, "turbo 40A71B"}, {&friction, px::cold_friction_40a82d, "friction 40A82D"}}) {
        std::array<float, 129> ours{}, reference{};
        ours.fill(7.0f), reference.fill(7.0f);
        ours_fn(ours.data());
        procedure->run(address(reference.data()));
        tally.compare_all_float(reference, ours, what);
    }
#if defined(SGN_TEST_SOURCE_ASM)
    {
        std::array<float, 129> a{}, b{};
        a.fill(7.0f), b.fill(7.0f);
        px::cold_torque_40a160(a.data());
        sgn_cold_torque_40a160(b.data());
        tally.compare_all_float(b, a, "torque native");
    }
#endif
    for (const auto family : all_families)
        for (unsigned n = 0; n < 20000; ++n) {
            const float v = in.draw(family);
            std::array<float, 1> lo{in.draw(Family::finite_bits)}, lr = lo;
            px::cold_launch_40a78b(&v, lo.data());
            launch.run(address(&v), address(lr.data()));
            tally.compare_all_float(lr, lo, "launch 40A78B");
            // 40A3E9: 20 source words to 20 separate destinations, then the name scan.
            std::array<float, 20> source{};
            in.fill(source, family);
            if (n % 8 == 0) source[n % 20] = std::bit_cast<float>(0x7fa00001u); // raw moves keep signalling NaNs
            std::array<std::uint8_t, 24> name{};
            for (auto &c : name) c = static_cast<std::uint8_t>(1 + in.next() % 200);
            name[in.next() % name.size()] = 0;
            const auto extent = static_cast<std::uint32_t>(in.next() % 30);
            std::array<float, 21> start{};
            in.fill(start, Family::finite_bits);
            auto ours = start, reference = start;
            std::array<void *, 20> od{}, rd{};
            for (unsigned i = 0; i < 20; ++i) { od[i] = &ours[i]; rd[i] = &reference[i]; }
            const std::array<std::uint32_t, 1> to{px::cold_template_40a3e9(source.data(), od.data(), name.data(), extent)},
                tr{static_cast<std::uint32_t>(templ.run(address(source.data()), address(rd.data()), address(name.data()), extent))};
            tally.compare(tr, to, {}, "template 40A3E9 count");
            tally.compare(reference, ours, {8, 9, 10}, "template 40A3E9"); // others: raw moves, strict
            if (n % 4 == 0) { // destinations inside the source: the FLD before the copy and the reloads show
                auto so = source, sr = source;
                std::array<void *, 20> ao{}, ar{};
                for (unsigned i = 0; i < 20; ++i) { ao[i] = &so[(i + 3) % 20]; ar[i] = &sr[(i + 3) % 20]; }
                ao[5] = ao[0], ar[5] = ar[0]; // a destination written twice: the FLD of word 0 precedes the copy
                const std::array<std::uint32_t, 1> ao_count{px::cold_template_40a3e9(so.data(), ao.data(), name.data(), extent)},
                    ar_count{static_cast<std::uint32_t>(templ.run(address(sr.data()), address(ar.data()), address(name.data()), extent))};
                tally.compare(ar_count, ao_count, {}, "template 40A3E9 aliased count");
                tally.compare_all_float(sr, so, "template 40A3E9 aliased");
            }
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
