#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include "sgn/detail/core_math.hpp"
// NEW (porting macOS/Linux, Fase 2): differential test of src/source_records_draw_portable.cpp against
// src/source_records_draw_x64.asm, run by tests/support/x87_asm_interpreter.hpp with FSIN supplied as CORE-MATH
// cr_sin (decision A), so every other operation is compared bit for bit. Built only without MASM.
constexpr bool native = false;
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_records_draw_portable_tests <src/source_records_draw_x64.asm>");
    const auto first_y = AsmProcedure::load(argv[1], "sgn_records_first_y_45955f");
    auto wave = AsmProcedure::load(argv[1], "sgn_records_wave_4595e8");
    wave.set_transcendentals([](double x) { return cr_sin(x); }, [](double x) { return cr_cos(x); });
    Inputs in{0x45955f4595e8ull};
    Tally tally;
    const auto integer = [&] {
        const auto r = in.next();
        return r % 3 == 0 ? static_cast<std::uint32_t>(r >> 32) : static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 20);
    };
    // Directed (constructed exactly): top and scroll equal after their roundings, so the
    // FSUBP result is +0 (operand order matters for the sign of zero).
    for (const auto &input : std::initializer_list<std::array<std::uint32_t, 3>>{
             {0x8c72fbabu, 0xc6397dceu, 0x3f649248u}, {0x70fc99e7u, 0x387e4cecu, 0x3f649248u}, {0x1af555d3u, 0x0d7aaae2u, 0x3f649249u}}) {
        std::array<std::uint32_t, 1> ours{}, reference{};
        px::records_first_y_45955f(input.data(), ours.data());
        first_y.run(address(input.data()), address(reference.data()));
        tally.compare(reference, ours, {}, "records first y, zero difference");
        if (ours[0] != 0) throw std::runtime_error("records first y: constructed case is not +0");
    }
    for (const auto family : all_families)
        for (unsigned n = 0; n < 80000; ++n) {
            { // 45955F: {visible-1, truncated scroll, scroll}
                const std::array<std::uint32_t, 3> input{integer(), integer(), std::bit_cast<std::uint32_t>(in.draw(family))};
                const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
                auto ours = start, reference = start;
                px::records_first_y_45955f(input.data(), ours.data());
                first_y.run(address(input.data()), address(reference.data()));
                tally.compare(reference, ours, {0}, "records first y 45955F");
            }
            { // 4595E8: {phase, odd row, odd phase, amplitude}
                const std::array<std::uint32_t, 4> input{std::bit_cast<std::uint32_t>(in.draw(family)), in.next() % 3 == 0 ? 0u : static_cast<std::uint32_t>(in.next()),
                                                         std::bit_cast<std::uint32_t>(in.draw(family)), std::bit_cast<std::uint32_t>(in.draw(family))};
                const std::array<std::uint32_t, 1> start{static_cast<std::uint32_t>(in.next())};
                auto ours = start, reference = start;
                px::records_wave_4595e8(input.data(), ours.data());
                wave.run(address(input.data()), address(reference.data()));
                tally.compare(reference, ours, {0}, "records wave 4595E8");
            }
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
