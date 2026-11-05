#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_race_lifecycle_portable.cpp
// against src/source_race_lifecycle_x64.asm, run by tests/support/x87_asm_interpreter.hpp
// everywhere (the native comparison on Windows covers the pointer-only leaves).
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_lifecycle_settle(std::uint32_t *);
extern "C" std::uint32_t sgn_lifecycle_spinner(std::uint32_t *);
extern "C" void sgn_lifecycle_results_hud(float *, std::uint32_t *, const std::uint32_t *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_race_lifecycle_portable_tests <src/source_race_lifecycle_x64.asm>");
    const auto load = [&](const char *name) { return AsmProcedure::load(argv[1], name); };
    const auto i32_float = load("sgn_lifecycle_i32_float"), float_low = load("sgn_lifecycle_float_low"), rolling = load("sgn_lifecycle_rolling"),
               finish = load("sgn_lifecycle_finish_speed"), settle = load("sgn_lifecycle_settle"), spinner = load("sgn_lifecycle_spinner"),
               add = load("sgn_score_factory_add"), layout = load("sgn_score_factory_layout"), hud = load("sgn_lifecycle_results_hud"),
               overlay = load("sgn_lifecycle_all_overlay_rate"), distance = load("sgn_trial_distance"), quotient = load("sgn_trial_quotient"),
               special = load("sgn_trial_special_offset"), normalize = load("sgn_trial_normalize");
    Inputs in{0x4445ee4447cbull};
    for (const float b : {0.25f, 1.0f, 4.0f, 10.0f, 360.0f, 100.0f, 0.1f, 30000.0f, 66.666664f}) in.add_boundary(b);
    Tally tally;
    using W1 = std::array<std::uint32_t, 1>;
    const auto word = [&](Family family) { return std::bit_cast<std::uint32_t>(in.draw(family)); };
    const auto integer = [&] {
        const auto r = in.next();
        return r % 3 == 0 ? static_cast<std::uint32_t>(r >> 32) : static_cast<std::uint32_t>(r >> 40) % 2000;
    };
    // Directed (exact search): 100 - (phase - value) against (100 - phase) + value, visible after the store.
    for (const auto &[value_bits, phase] : std::initializer_list<std::array<std::uint32_t, 2>>{{0xc269a228u, 0x29894000u}, {0xc21b29c8u, 0x298d4000u}}) {
        std::array<std::uint32_t, 2> o{value_bits, 1}, r = o;
        px::lifecycle_results_hud(reinterpret_cast<float *>(&o[0]), &o[1], &phase);
        hud.run(address(&r[0]), address(&r[1]), address(&phase));
        tally.compare(r, o, {}, "results hud, directed");
    }
    for (const auto family : all_families)
        for (unsigned n = 0; n < 20000; ++n) {
            const auto i = integer();
            const float a = in.draw(family), b = in.draw(family), c = in.draw(family);
            tally.compare(W1{i32_float.run_float({i})}, W1{std::bit_cast<std::uint32_t>(px::lifecycle_i32_float(i))}, {}, "i32 float");
            tally.compare(W1{static_cast<std::uint32_t>(float_low.run(address(&a)))}, W1{px::lifecycle_float_low(&a)}, {}, "float low");
            tally.compare(W1{static_cast<std::uint32_t>(rolling.run(address(&a), address(&b))) & 1u}, W1{px::lifecycle_rolling(&a, &b)}, {}, "rolling");
            {
                std::array<std::uint32_t, 2> o{word(Family::finite_bits), word(Family::finite_bits)}, r = o;
                px::lifecycle_finish_speed(&a, o.data());
                finish.run(address(&a), address(r.data()));
                tally.compare(r, o, {0}, "finish speed");
            }
            {
                std::array<std::uint32_t, 3> start{word(family), word(family), word(family)};
                if (n % 4 == 0) start = {std::bit_cast<std::uint32_t>(a * 1e-3f), std::bit_cast<std::uint32_t>(b * 1e-4f), std::bit_cast<std::uint32_t>(c * 1e-4f)};
                auto o = start, r = start;
                const W1 ro{px::lifecycle_settle(o.data())}, rr{static_cast<std::uint32_t>(settle.run(address(r.data())))};
                tally.compare(rr, ro, {}, "settle result");
                tally.compare(r, o, {0, 1, 2}, "settle");
#if defined(SGN_TEST_SOURCE_ASM)
                auto x = start;
                tally.compare(W1{sgn_lifecycle_settle(x.data())}, ro, {}, "settle native result");
                tally.compare(x, o, {0, 1, 2}, "settle native");
#endif
            }
            {
                std::array<std::uint32_t, 3> start{word(family), word(family), static_cast<std::uint32_t>(in.next() % 3)};
                if (n % 3 == 0) { start[0] = std::bit_cast<std::uint32_t>(std::fabs(a) * 0.03f); start[1] = std::bit_cast<std::uint32_t>(4.0f + std::fabs(b) * 1e-3f); }
                auto o = start, r = start;
                const W1 ro{px::lifecycle_spinner(o.data())}, rr{static_cast<std::uint32_t>(spinner.run(address(r.data())))};
                tally.compare(rr, ro, {}, "spinner result");
                tally.compare(r, o, {0, 1}, "spinner");
#if defined(SGN_TEST_SOURCE_ASM)
                auto x = start;
                tally.compare(W1{sgn_lifecycle_spinner(x.data())}, ro, {}, "spinner native result");
                tally.compare(x, o, {0, 1}, "spinner native");
#endif
            }
            {
                std::array<float, 1> o{a}, r{a};
                px::score_factory_add(o.data(), i);
                add.run(address(r.data()), i);
                tally.compare_all_float(r, o, "factory add");
            }
            {
                std::array<float, 0x100 / 4> start{};
                in.fill(start, Family::finite_bits);
                start[0xbc / 4] = a, start[0xc0 / 4] = b;
                const auto mode = static_cast<std::uint32_t>(in.next() % 5);
                auto o = start, r = start;
                px::score_factory_layout(o.data(), mode);
                layout.run(address(r.data()), mode);
                tally.compare_all_float(r, o, "factory layout");
            }
            {
                const auto phase = n % 5 == 0 ? std::bit_cast<std::uint32_t>(a + 0.05f) : word(family);
                std::array<std::uint32_t, 2> start{std::bit_cast<std::uint32_t>(a), static_cast<std::uint32_t>(n % 7 == 0 ? 0 : 1)};
                auto o = start, r = start;
                px::lifecycle_results_hud(reinterpret_cast<float *>(&o[0]), &o[1], &phase);
                hud.run(address(&r[0]), address(&r[1]), address(&phase));
                tally.compare(r, o, {0}, "results hud");
#if defined(SGN_TEST_SOURCE_ASM)
                auto x = start;
                sgn_lifecycle_results_hud(reinterpret_cast<float *>(&x[0]), &x[1], &phase);
                tally.compare(x, o, {0}, "results hud native");
#endif
            }
            {
                const double rate0 = n % 2 ? double(a) : std::bit_cast<double>(in.next());
                std::array<double, 1> ro{rate0}, rr{rate0};
                std::array<float, 1> fo{}, fr{};
                px::lifecycle_all_overlay_rate(ro.data(), fo.data());
                overlay.run(address(rr.data()), address(fr.data()));
                tally.compare(std::array<std::uint64_t, 1>{std::bit_cast<std::uint64_t>(rr[0])}, std::array<std::uint64_t, 1>{std::bit_cast<std::uint64_t>(ro[0])}, {}, "overlay rate");
                tally.compare_all_float(fr, fo, "overlay out");
            }
            tally.compare(W1{distance.run_float({i, address(&a)})}, W1{std::bit_cast<std::uint32_t>(px::trial_distance(i, &a))}, {0}, "trial distance");
            {
                std::array<float, 1> qo{}, qr{};
                const W1 o{px::trial_quotient(i, &a, &b, qo.data())}, r{static_cast<std::uint32_t>(quotient.run(i, address(&a), address(&b), address(qr.data())))};
                tally.compare(r, o, {}, "trial quotient");
                tally.compare_all_float(qr, qo, "trial quotient store");
            }
            tally.compare(W1{static_cast<std::uint32_t>(special.run(i, address(&a)))}, W1{px::trial_special_offset(i, &a)}, {}, "trial special offset");
            {
                std::array<float, 4> o{a, b, c, 7.0f}, r = o;
                if (n % 9 == 0) o = r = {0.0f, -0.0f, 0.0f, 7.0f};
                px::trial_normalize(o.data());
                normalize.run(address(r.data()));
                tally.compare_all_float(r, o, "trial normalize");
            }
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
