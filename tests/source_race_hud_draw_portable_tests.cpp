#include "sgn/source_race_hud_draw_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_race_hud_draw_portable.cpp
// against src/source_race_hud_draw_x64.asm, run by tests/support/x87_asm_interpreter.hpp
// everywhere and, on Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
using sgn::retail::HudElementLayout;
using sgn::retail::RaceHudLayout;
using sgn::retail::detail::SourceHudEnergyRatioArguments;
extern "C" void sgn_hud_layout_x87(const float *, const float *, const HudElementLayout *, HudElementLayout *);
extern "C" std::uint32_t sgn_hud_displacement_x87(const float *, RaceHudLayout *, const unsigned *);
extern "C" std::uint32_t sgn_hud_energy_ratio_x87(const SourceHudEnergyRatioArguments *);
extern "C" std::uint32_t sgn_hud_energy_phase_x87(const float *);
extern "C" std::uint32_t sgn_hud_energy_volume_x87(const float *, const float *);
extern "C" void sgn_hud_energy_draw_x87(std::uint32_t *, const float *, const HudElementLayout *);
extern "C" void sgn_hud_notice_first_x87(std::uint32_t *, std::uint32_t, std::uint32_t, float *);
extern "C" void sgn_hud_notice_second_x87(std::uint32_t *, const float *, std::uint32_t);
extern "C" void sgn_hud_finish_x87(std::uint32_t *, const std::uint32_t *, std::uint32_t);
extern "C" void sgn_hud_start_x87(std::uint32_t *, const std::uint32_t *, std::uint32_t);
extern "C" std::uint32_t sgn_hud_wrong_y_x87(const std::uint32_t *);
extern "C" std::uint32_t sgn_hud_notice_y_x87(std::uint32_t);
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
// Signed layout factors: small percentages, large and extreme 32-bit words.
std::int32_t factor(Inputs &in) {
    const auto r = in.next();
    switch (r % 4) {
    case 0: return static_cast<std::int32_t>(r >> 8) % 201 - 100;
    case 1: return static_cast<std::int32_t>(r >> 32);
    case 2: return (r >> 8) % 2 ? std::numeric_limits<std::int32_t>::max() : std::numeric_limits<std::int32_t>::min();
    default: return static_cast<std::int32_t>(r >> 8) % 3 - 1;
    }
}
std::uint32_t ticks(Inputs &in) {
    const auto r = in.next();
    return r % 3 == 0 ? static_cast<std::uint32_t>(r >> 32) : r % 3 == 1 ? static_cast<std::uint32_t>(r >> 40) % 600 : 0xffffffffu - static_cast<std::uint32_t>(r >> 40) % 4;
}
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_race_hud_draw_portable_tests <src/source_race_hud_draw_x64.asm>");
    const char *file = argv[1];
    const auto layout = AsmProcedure::load(file, "sgn_hud_layout_x87");
    const auto displacement = AsmProcedure::load(file, "sgn_hud_displacement_x87");
    const auto energy_ratio = AsmProcedure::load(file, "sgn_hud_energy_ratio_x87");
    const auto energy_phase = AsmProcedure::load(file, "sgn_hud_energy_phase_x87");
    const auto energy_volume = AsmProcedure::load(file, "sgn_hud_energy_volume_x87");
    const auto energy_draw = AsmProcedure::load(file, "sgn_hud_energy_draw_x87");
    const auto notice_first = AsmProcedure::load(file, "sgn_hud_notice_first_x87");
    const auto notice_second = AsmProcedure::load(file, "sgn_hud_notice_second_x87");
    const auto finish = AsmProcedure::load(file, "sgn_hud_finish_x87");
    const auto start = AsmProcedure::load(file, "sgn_hud_start_x87");
    const auto wrong_y = AsmProcedure::load(file, "sgn_hud_wrong_y_x87");
    const auto notice_y = AsmProcedure::load(file, "sgn_hud_notice_y_x87");
    Inputs in{0x447d86449400ull};
    for (const auto bits : {0x42c80000u, 0x43000000u, 0xc3000000u, 0x43480000u, 0x43800000u, 0x42000000u, 0x42bccccdu,
                            0x41600000u, 0x42333333u, 0x42a4cccdu, 0x3fc00000u, 0x42840000u, 0x440f8000u, 0x42acccccu,
                            0xc2cccccdu, 0xc2a00000u, 0x3c23d70au})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;

    const auto check_layout = [&](float value, float countdown, const std::array<float, 6> &input) {
        std::array<float, 6> ours = floats<6>(in, Family::finite_bits);
        auto reference = ours;
        px::hud_layout(&value, &countdown, input.data(), ours.data());
        layout.run(address(&value), address(&countdown), address(input.data()), address(reference.data()));
        tally.compare_all_float(reference, ours, "layout 447D86");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<float, 6> real = floats<6>(in, Family::finite_bits);
        auto real_ours = real;
        sgn_hud_layout_x87(&value, &countdown, reinterpret_cast<const HudElementLayout *>(input.data()), reinterpret_cast<HudElementLayout *>(real.data()));
        px::hud_layout(&value, &countdown, input.data(), real_ours.data());
        tally.compare_all_float(real, real_ours, "layout native");
#endif
    };
    const auto layout_input = [&](Family family) {
        auto v = floats<6>(in, family);
        for (const unsigned k : {2u, 3u}) v[k] = std::bit_cast<float>(factor(in));
        return v;
    };
    const auto check_displacement = [&](float x, float y, unsigned selected, Family family) {
        std::array<float, 2> d{x, y};
        std::vector<float> start_image(4 * 157);
        in.fill(start_image, family);
        auto ours = start_image, reference = start_image;
        const Word o{px::hud_displacement(d.data(), ours.data(), &selected)};
        const Word r{static_cast<std::uint32_t>(displacement.run(address(d.data()), address(reference.data()), address(&selected)))};
        tally.compare(r, o, {}, "displacement 44AC9F result");
        tally.compare(std::span(reinterpret_cast<const std::uint8_t *>(reference.data()), reference.size() * 4),
                      std::span(reinterpret_cast<const std::uint8_t *>(ours.data()), ours.size() * 4), {}, "displacement 44AC9F");
#if defined(SGN_TEST_SOURCE_ASM)
        auto real = start_image;
        tally.compare(Word{sgn_hud_displacement_x87(d.data(), reinterpret_cast<RaceHudLayout *>(real.data()), &selected)}, o, {}, "displacement native result");
        tally.compare(std::span(reinterpret_cast<const std::uint8_t *>(real.data()), real.size() * 4),
                      std::span(reinterpret_cast<const std::uint8_t *>(ours.data()), ours.size() * 4), {}, "displacement native");
#endif
    };
    const auto check_ratio = [&](float energy, float capacity, unsigned selected, float threshold) {
        std::array<std::uint32_t, 2> ours{0x5a5a5a5au, 0xa5a5a5a5u}, reference = ours;
        const sgn::retail::detail::SourceHudEnergyRatioArguments o{&energy, &capacity, &selected, &threshold, reinterpret_cast<float *>(&ours[0]), &ours[1]},
            r{&energy, &capacity, &selected, &threshold, reinterpret_cast<float *>(&reference[0]), &reference[1]};
        const Word ro{px::hud_energy_ratio(&o)}, rr{static_cast<std::uint32_t>(energy_ratio.run(address(&r)))};
        tally.compare(rr, ro, {}, "energy ratio 449400 result");
        tally.compare(reference, ours, {0}, "energy ratio 449400");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<std::uint32_t, 2> real{0x5a5a5a5au, 0xa5a5a5a5u};
        const sgn::retail::detail::SourceHudEnergyRatioArguments n{&energy, &capacity, &selected, &threshold, reinterpret_cast<float *>(&real[0]), &real[1]};
        tally.compare(Word{sgn_hud_energy_ratio_x87(&n)}, ro, {}, "energy ratio native result");
        tally.compare(real, ours, {0}, "energy ratio native");
#endif
    };
    const auto check_ftol = [&](float a, float b) {
        const Word po{px::hud_energy_phase(&a)}, pr{static_cast<std::uint32_t>(energy_phase.run(address(&a)))};
        tally.compare(pr, po, {}, "energy phase");
        const Word vo{px::hud_energy_volume(&a, &b)}, vr{static_cast<std::uint32_t>(energy_volume.run(address(&a), address(&b)))};
        tally.compare(vr, vo, {}, "energy volume");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(Word{sgn_hud_energy_phase_x87(&a)}, po, {}, "energy phase native");
        tally.compare(Word{sgn_hud_energy_volume_x87(&a, &b)}, vo, {}, "energy volume native");
#endif
    };
    const auto check_y = [&](float y, std::uint32_t animation) {
        const auto y_bits = std::bit_cast<std::uint32_t>(y);
        const Word wo{px::hud_wrong_y(&y_bits)}, wr{static_cast<std::uint32_t>(wrong_y.run(address(&y_bits)))};
        tally.compare(wr, wo, {0}, "wrong-way y");
        const Word no{px::hud_notice_y(animation)}, nr{static_cast<std::uint32_t>(notice_y.run(animation))};
        tally.compare(nr, no, {}, "notice y");
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(Word{sgn_hud_wrong_y_x87(&y_bits)}, wo, {0}, "wrong-way y native");
        tally.compare(Word{sgn_hud_notice_y_x87(animation)}, no, {}, "notice y native");
#endif
    };

    // Directed: the 100 clamp exactly at, above and below; the 128 clamps; zero and NaN energy.
    for (const float v : {100.0f, std::nextafter(100.0f, 0.0f), std::nextafter(100.0f, 200.0f), 50.0f, -0.0f, Inputs::host_default_nan()})
        for (const float c : {0.0f, -0.0f, 0x1p-30f, -0x1p-30f})
            check_layout(v, c, layout_input(Family::typical));
    // Directed (exact binary64 search): factor*value*0.01 whose association shows after the
    // binary32 store; X cancels the leading part of the product.
    for (const auto &[factor_word, value_bits, x_bits] : std::initializer_list<std::array<std::uint32_t, 3>>{
             {1029209337u, 0xc22624f9u, 0x4dcbd843u}, {1634752367u, 0x42be557au, 0xceb97589u},
             {std::uint32_t(-2037719641), 0xc2c10976u, 0xceea753du}, {std::uint32_t(-987760795), 0xc21dff8fu, 0xcdba0b1bu},
             {std::uint32_t(-1820527899), 0xc2a7c20au, 0xceb60992u}, {std::uint32_t(-1896965505), 0xc23b4efau, 0xce53c930u}}) {
        const float x = std::bit_cast<float>(x_bits), w = std::bit_cast<float>(factor_word);
        check_layout(std::bit_cast<float>(value_bits), 0.0f, {x, x, w, w, 0.0f, 0.0f});
    }
    for (const float x : {128.0f, -128.0f, std::nextafter(128.0f, 0.0f), std::nextafter(128.0f, 200.0f), std::nextafter(-128.0f, 0.0f),
                          std::nextafter(-128.0f, -200.0f), Inputs::host_default_nan(), std::bit_cast<float>(0x7fa00001u), INFINITY, -INFINITY})
        for (const float y : {128.0f, -128.0f, std::nextafter(128.0f, 200.0f), std::nextafter(-128.0f, -200.0f), Inputs::host_default_nan(), 3.0f})
            for (const unsigned s : {0u, 3u, 4u, 0xffffffffu})
                check_displacement(x, y, s, Family::typical);
    for (const float e : {0.0f, -0.0f, Inputs::host_default_nan(), 1.0f, 0x1p-149f})
        for (const float t : {0.5f, 1.0f, 2.0f})
            check_ratio(e, e == 1.0f ? 1.0f / t : 2.0f, 2u, t);
    // Directed: products at the signed 64-bit limits and around integers.
    for (const float a : {0x1p54f, -0x1p54f, std::nextafter(0x1p56f, 0.0f), 0x1p57f, 1.0f / 200.0f, -1.0f / 200.0f, 0.5f, 2.5f})
        for (const float b : {0.0f, -0x1p55f, 0.125f, -0.125f, std::nextafter(0.125f, 0.0f)})
            check_ftol(a, b);
    for (const std::uint32_t a : {0u, 480u, 481u, 0xffffffffu, 0x80000000u, 0x01000001u})
        check_y(-80.0f, a);

    for (const auto family : all_families) {
        for (unsigned n = 0; n < 20000; ++n) {
            check_layout(in.draw(family), in.draw(family), layout_input(family));
            check_displacement(in.draw(family), in.draw(family), static_cast<unsigned>(in.next() % 6), family);
            {
                const float energy = in.draw(family), capacity = in.draw(family);
                const float threshold = n % 4 == 0 ? static_cast<float>(double(energy) / double(capacity)) : in.draw(family);
                check_ratio(energy, capacity, static_cast<unsigned>(in.next()), threshold);
            }
            check_ftol(in.draw(family), in.draw(family));
            check_y(in.draw(family), ticks(in));
            { // 4494C3: energy bar record and element0.
                const float ratio = in.draw(family);
                const auto element0 = floats<6>(in, family);
                const auto sentinel = floats<35>(in, Family::finite_bits);
                auto ours = sentinel, reference = sentinel;
                px::hud_energy_draw(ours.data(), &ratio, element0.data());
                energy_draw.run(address(reference.data()), address(&ratio), address(element0.data()));
                tally.compare_all_float(reference, ours, "energy draw 4494C3");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                sgn_hud_energy_draw_x87(reinterpret_cast<std::uint32_t *>(real.data()), &ratio, reinterpret_cast<const HudElementLayout *>(element0.data()));
                tally.compare_all_float(real, ours, "energy draw native");
#endif
            }
            { // 449A1B, 449AC1, finish and start notices.
                const auto sentinel = floats<14>(in, Family::finite_bits);
                const std::uint32_t t = ticks(in), texture = static_cast<std::uint32_t>(in.next());
                auto ours = sentinel, reference = sentinel; // word 13: the motion output
                px::hud_notice_first(ours.data(), t, texture, &ours[13]);
                notice_first.run(address(reference.data()), t, texture, address(&reference[13]));
                tally.compare_all_float(reference, ours, "notice first 449A1B");
                const float motion = in.draw(family);
                ours = sentinel, reference = sentinel;
                px::hud_notice_second(ours.data(), &motion, texture);
                notice_second.run(address(reference.data()), address(&motion), texture);
                tally.compare_all_float(reference, ours, "notice second 449AC1");
                ours = sentinel, reference = sentinel;
                px::hud_finish(ours.data(), &motion, texture);
                finish.run(address(reference.data()), address(&motion), texture);
                tally.compare_all_float(reference, ours, "finish notice");
                ours = sentinel, reference = sentinel;
                px::hud_start(ours.data(), &motion, texture);
                start.run(address(reference.data()), address(&motion), texture);
                tally.compare_all_float(reference, ours, "start notice");
#if defined(SGN_TEST_SOURCE_ASM)
                auto real = sentinel;
                auto *w = reinterpret_cast<std::uint32_t *>(real.data());
                sgn_hud_notice_first_x87(w, t, texture, &real[13]);
                px::hud_notice_first(ours.data(), t, texture, &(ours = sentinel)[13]);
                tally.compare_all_float(real, ours, "notice first native");
                const auto *m = reinterpret_cast<const std::uint32_t *>(&motion);
                real = sentinel, ours = sentinel;
                sgn_hud_notice_second_x87(w, &motion, texture);
                px::hud_notice_second(ours.data(), &motion, texture);
                tally.compare_all_float(real, ours, "notice second native");
                real = sentinel, ours = sentinel;
                sgn_hud_finish_x87(w, m, texture);
                px::hud_finish(ours.data(), &motion, texture);
                tally.compare_all_float(real, ours, "finish native");
                real = sentinel, ours = sentinel;
                sgn_hud_start_x87(w, m, texture);
                px::hud_start(ours.data(), &motion, texture);
                tally.compare_all_float(real, ours, "start native");
#endif
            }
        }
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
