#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include <span>

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_score_popup_update_portable.cpp
// against src/source_score_popup_update_x64.asm, run by tests/support/x87_asm_interpreter.hpp
// everywhere and, on Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_score_prefix_40179a(void *, const void *);
extern "C" std::uint32_t sgn_source_score_overlay_401a10(void *, float *);
extern "C" void sgn_source_score_tail_401a93(void *);
extern "C" void sgn_source_score_sparkle_401064(void *, std::uint32_t *, const float *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_score_popup_update_portable_tests <src/source_score_popup_update_x64.asm>");
    const auto prefix = AsmProcedure::load(argv[1], "sgn_source_score_prefix_40179a"), overlay = AsmProcedure::load(argv[1], "sgn_source_score_overlay_401a10"),
               tail = AsmProcedure::load(argv[1], "sgn_source_score_tail_401a93"), sparkle = AsmProcedure::load(argv[1], "sgn_source_score_sparkle_401064");
    Inputs in{0x40179a401a10ull};
    for (const float b : {360.0f, 60.0f, 166.66667f, 0.0f}) in.add_boundary(b);
    Tally tally;
    using Popup = std::array<float, 0x138 / 4>;
    const auto put = [](Popup &p, std::size_t offset, std::uint32_t v) { std::memcpy(reinterpret_cast<std::uint8_t *>(p.data()) + offset, &v, 4); };
    // Directed (exact constructions): speed squared on either side of the gravity limit depending on
    // the summation order; a turn ramp whose association shows through a cancelling angle; signalling
    // NaNs in the values copied raw when channels 0x10 and 0x08 are off (words 20 and 24, strict).
    {
        const auto run_prefix = [&](const Popup &start, const std::array<float, 4> &gravity, const char *what) {
            auto o = start, r = start;
            px::score_prefix_40179a(o.data(), gravity.data());
            prefix.run(address(r.data()), address(gravity.data()));
            const auto bytes = [](const Popup &p) { return std::span(reinterpret_cast<const std::uint8_t *>(p.data()), sizeof p); };
            tally.compare_words(bytes(r), bytes(o), [](unsigned w) { return w != 20 && w != 24; }, what);
        };
        for (const auto &v : {std::array<std::uint32_t, 3>{0x4326aa41u, 0x3f3b997eu, 0x3996c358u}, std::array<std::uint32_t, 3>{0x4326aa2du, 0x3f4c98ffu, 0x39bfdda8u}}) {
            Popup p{};
            put(p, 0x14, v[0]), put(p, 0x18, v[1]), put(p, 0x1c, v[2]), put(p, 0x24, 0x3f800000u);
            run_prefix(p, {1.0f, 2.0f, 3.0f, 0.0f}, "score prefix, speed at the limit");
        }
        for (const auto &[t, in_bits, k_bits, angle_bits] : std::initializer_list<std::array<std::uint32_t, 4>>{
                 {86, 0x437e372bu, 0x42ac8c30u, 0xc26459dbu}, {188, 0x439440e7u, 0xc31961d7u, 0x4260857eu}}) {
            Popup p{};
            put(p, 0x10, 0x01), put(p, 0x28, t), put(p, 0x2c, 1000), put(p, 0x68, in_bits), put(p, 0x64, k_bits), put(p, 0x70, angle_bits);
            put(p, 0x18, 0x43000000u); // above the terminal height: no gravity
            run_prefix(p, {0.0f, 0.0f, 0.0f, 0.0f}, "score prefix, turn ramp");
        }
        for (const auto &[t, v_bits, in_bits] : std::initializer_list<std::array<std::uint32_t, 3>>{
                 {0x027a8f7cu, 0x3fe661c8u, 0x50954ef0u}, {0x406ee83bu, 0x3fb73200u, 0x50e34c90u}}) {
            Popup q{};
            put(q, 0x10, 0x10), put(q, 0x28, t), put(q, 0x54, v_bits), put(q, 0x58, in_bits), put(q, 0x18, 0x43000000u);
            run_prefix(q, {0.0f, 0.0f, 0.0f, 0.0f}, "score prefix, fade-in ramp"); // t * v / in, large age
        }
        Popup p{};
        put(p, 0x54, 0x7fa00001u), put(p, 0x44, 0xffa00002u), put(p, 0x18, 0x43000000u);
        run_prefix(p, {0.0f, 0.0f, 0.0f, 0.0f}, "score prefix, raw copies");
    }
    for (const auto family : all_families)
        for (unsigned n = 0; n < 15000; ++n) {
            Popup start{};
            in.fill(start, family);
            // Integer fields from the record base: flags +0x10, age +0x28 (R10+0x10), lifetime +0x2c (R10+0x14), mode +0x98 (R10+0x80).
            put(start, 0x10, static_cast<std::uint32_t>(in.next()) & 0x3fu);
            if (n % 2) {
                const auto lifetime = static_cast<std::uint32_t>(10 + in.next() % 200);
                put(start, 0x2c, lifetime);
                put(start, 0x28, static_cast<std::uint32_t>(in.next() % (lifetime + 5)));
                for (const std::size_t o : {0x58u, 0x5cu, 0x48u, 0x4cu, 0x68u, 0x6cu, 0x74u, 0x78u, 0xa4u, 0xa8u})
                    start[o / 4] = float(in.next() % 60); // fade/turn durations and values
                for (const std::size_t o : {0x7cu, 0x80u, 0x84u}) put(start, o, static_cast<std::uint32_t>(in.next())); // colours
            } else {
                put(start, 0x28, static_cast<std::uint32_t>(in.next()));
                put(start, 0x2c, static_cast<std::uint32_t>(in.next()));
            }
            put(start, 0x98, n % 3 ? 1u : static_cast<std::uint32_t>(in.next() % 3));
            std::array<float, 4> gravity{};
            in.fill(gravity, family);
            auto o = start, r = start;
            px::score_prefix_40179a(o.data(), gravity.data());
            prefix.run(address(r.data()), address(gravity.data()));
            tally.compare_all_float(r, o, "score prefix 40179A");
            [[maybe_unused]] const auto after_prefix = o;
            std::array<float, 2> xo{in.draw(Family::finite_bits), in.draw(Family::finite_bits)}, xr = xo;
            [[maybe_unused]] const auto xy_start = xo;
            const std::array<std::uint32_t, 1> ro{px::score_overlay_401a10(o.data(), xo.data())},
                rr{static_cast<std::uint32_t>(overlay.run(address(r.data()), address(xr.data())))};
            tally.compare(rr, ro, {}, "score overlay result");
            tally.compare_all_float(r, o, "score overlay 401A10");
            tally.compare_all_float(xr, xo, "score overlay xy");
            [[maybe_unused]] const auto after_overlay = o;
            [[maybe_unused]] const auto xy_overlay = xo;
            [[maybe_unused]] const auto overlay_result = ro[0];
            px::score_tail_401a93(o.data());
            tail.run(address(r.data()));
            tally.compare_all_float(r, o, "score tail 401A93");
            [[maybe_unused]] const auto after_tail = o;
            std::uint32_t so = static_cast<std::uint32_t>(in.next()), sr = so;
            [[maybe_unused]] const std::uint32_t so_start = so;
            const std::array<float, 2> xy{in.draw(family), in.draw(family)};
            px::score_sparkle_401064(o.data(), &so, xy.data());
            sparkle.run(address(r.data()), address(&sr), address(xy.data()));
            tally.compare_all_float(r, o, "score sparkle 401064");
            tally.compare(std::array<std::uint32_t, 1>{sr}, std::array<std::uint32_t, 1>{so}, {}, "score random state");
#if defined(SGN_TEST_SOURCE_ASM)
            // The same four steps on the real assembly, each from the state the translation started from.
            auto x = start;
            sgn_source_score_prefix_40179a(x.data(), gravity.data());
            tally.compare_all_float(x, after_prefix, "score prefix native");
            auto xn = xy_start;
            x = after_prefix;
            tally.compare(std::array<std::uint32_t, 1>{sgn_source_score_overlay_401a10(x.data(), xn.data())},
                          std::array<std::uint32_t, 1>{overlay_result}, {}, "score overlay native result");
            tally.compare_all_float(x, after_overlay, "score overlay native");
            tally.compare_all_float(xn, xy_overlay, "score overlay native xy");
            sgn_source_score_tail_401a93(x.data());
            tally.compare_all_float(x, after_tail, "score tail native");
            std::uint32_t random_native = so_start;
            sgn_source_score_sparkle_401064(x.data(), &random_native, xy.data());
            tally.compare_all_float(x, o, "score sparkle native");
            tally.compare(std::array<std::uint32_t, 1>{random_native}, std::array<std::uint32_t, 1>{so}, {}, "score random native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
