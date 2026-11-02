#include "sgn/detail/source_scene_power_run.hpp"
#include "sgn/detail/core_math.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): src/source_scene_crt_power_portable.cpp against
// src/source_scene_crt_power_x64.asm. Every path that does not reach the x87 transcendental core
// (transport admission, special exponent/base, zero and negative base) runs in
// tests/support/x87_asm_interpreter.hpp and the whole call record is compared bit for bit.
// The core is decision A (CORE-MATH cr_pow): there the record is checked against cr_pow and the
// source classification (underflow/overflow, bypass 636528). Built only without MASM.
namespace {
using namespace sgn::test::x87;
using sgn::retail::SourceScenePowerArguments;
using sgn::retail::detail::SourceScenePowerRun;
namespace px = sgn::retail::portable_x87;
std::uint32_t high(double v) { return static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(v) >> 32); }
bool reaches_core(double base, double exponent) {
    return std::isfinite(exponent) && std::isfinite(base) && !(base <= 0.0);
}
}

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_scene_crt_power_portable_tests <src/source_scene_crt_power_x64.asm>");
    const auto power = AsmProcedure::load(argv[1], "sgn_scene_crt_power_462bb0");
    Inputs in{0x462bb0466245ull};
    Tally tally;
    std::uint64_t core = 0, interpreted = 0;
    const auto check = [&](double base, double exponent, std::uint16_t control, std::uint16_t status, std::uint32_t bypass) {
        SourceScenePowerArguments args{};
        px::store_f80(&args, 0, exponent);
        px::store_f80(&args, 10, base);
        args.control = control;
        args.status = status;
        SourceScenePowerRun initial{};
        initial.input = &args;
        initial.actual_bypass_636528 = &bypass;
        auto *raw = reinterpret_cast<std::uint8_t *>(&initial) + 16;
        for (std::size_t k = 0; k < sizeof initial - 16; ++k) raw[k] = static_cast<std::uint8_t>(in.next());
        auto ours = initial;
        const std::array<std::uint32_t, 1> code_ours{px::scene_crt_power_462bb0(&ours)};
        const bool admitted = (status & 0x3800) == 0x3000;
        const bool core_path = admitted && control == 0x027f && reaches_core(base, exponent);
        if (admitted && control != 0x027f) { // NEW boundary: no x87 state to compute or classify with
            auto expected = initial;
            expected.argument_base = std::bit_cast<std::uint64_t>(base);
            expected.argument_exponent = std::bit_cast<std::uint64_t>(exponent);
            expected.source_saved_control = control;
            expected.source_temporary_control = static_cast<std::uint16_t>((control & 0x300u) | 0x7fu);
            expected.source_frontier = 0x462bd5, expected.required_child = 0x466245;
            expected.source_status = static_cast<std::uint16_t>((status & 0x45ffu) | (status & 0x80u) << 8 | 7u << 11);
            tally.compare(expected, ours, {}, "POW other control word");
            tally.compare(std::array<std::uint32_t, 1>{1}, code_ours, {}, "POW other control word code");
            return;
        }
        if (!core_path) { // the interpreter runs these paths literally
            auto reference = initial;
            const std::array<std::uint32_t, 1> code_ref{static_cast<std::uint32_t>(power.run(address(&reference)))};
            tally.compare(reference, ours, {}, "POW record");
            tally.compare(code_ref, code_ours, {}, "POW code");
            ++interpreted;
            return;
        }
        ++core;
        auto expected = initial;
        const double result = cr_pow(base, exponent);
        expected.argument_base = std::bit_cast<std::uint64_t>(base);
        expected.argument_exponent = std::bit_cast<std::uint64_t>(exponent);
        expected.source_saved_control = control;
        const auto st = static_cast<std::uint16_t>((status & 0x45ffu) | (status & 0x80u) << 8 | 7u << 11);
        std::uint32_t code = 0;
        if (bypass == 0) {
            expected.result_spill = std::bit_cast<std::uint64_t>(result);
            expected.result_classification = high(result) & 0x7ff00000u;
            if (expected.result_classification == 0) code = 3, expected.source_frontier = 0x46632b, expected.required_child = 0x46636a;
            if (expected.result_classification == 0x7ff00000u) code = 3, expected.source_frontier = 0x466332, expected.required_child = 0x466393;
        }
        expected.source_status = st;
        if (code == 0) px::store_f80(&expected.output, 0, result);
        tally.compare(expected, ours, {}, "POW core record");
        tally.compare(std::array<std::uint32_t, 1>{code}, code_ours, {}, "POW core code");
    };
    const auto status_with_top = [&](unsigned top) {
        return static_cast<std::uint16_t>((in.next() & 0xc7ffu) | top << 11);
    };
    // Directed: the color-table calls (256^2, i^2, 128^e, i^e) and every special operand class.
    for (int i = 0; i <= 256; ++i) check(double(i), 2.0, 0x027f, 0x3000, 0);
    const std::array<double, 12> specials{0.0, -0.0, -1.0, -2.5, INFINITY, -INFINITY, Inputs::host_default_nan(),
                                          4.9e-324, 1e-310, 2.0, 1e300, 0.5};
    for (const double b : specials)
        for (const double e : specials)
            for (const std::uint32_t bypass : {0u, 1u})
                check(b, e, 0x027f, status_with_top(6), bypass);
    check(1e300, 2.0, 0x027f, 0x3000, 0);  // overflow classification
    check(1e-300, 2.0, 0x027f, 0x3000, 0); // underflow classification
    for (const auto family : all_families) {
        for (unsigned n = 0; n < 20000; ++n) {
            const double base = n % 3 == 0 ? std::fabs(in.draw(family)) : in.draw(family);
            const double exponent = in.draw(family);
            const unsigned top = n % 10 == 0 ? static_cast<unsigned>(in.next() % 8) : 6u;
            const std::uint16_t control = n % 25 == 0 ? static_cast<std::uint16_t>(in.next()) : std::uint16_t{0x027f};
            check(base, exponent, control, status_with_top(top), static_cast<std::uint32_t>(in.next() % 2));
        }
    }
    tally.report(false);
    std::cout << "{\"interpreted_records\":" << interpreted << ",\"core_records\":" << core << "}\n";
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
