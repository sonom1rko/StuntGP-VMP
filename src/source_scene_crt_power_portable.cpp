#include "sgn/detail/source_scene_power_run.hpp"
#include "sgn/detail/core_math.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): sgn_scene_crt_power_462bb0 without MASM, following
// src/source_scene_crt_power_x64.asm branch by branch: same codes, frontier/child sites, record
// fields and store order. Decision A (docs/PORTING-STATUS.md): the x87 core FYL2X / FRNDINT /
// F2XM1 / FSCALE becomes CORE-MATH cr_pow, correctly rounded binary64, whose result can differ
// from the x87 one in the last bit.
//
// x87 state on this host: there is no physical x87 stack, so the "empty stack" admission always
// holds; the captured status word must still carry TOP 6. Only the captured control word 0x027F
// (429510, the one capture writes) is reproduced: another control word would make the source
// compute and classify with a different precision and with real sticky flags, so it stops at a
// NEW boundary (code 1, 462BD5 -> 466245) instead of inventing that state. source_status (read by
// no game code) is the status word the source stores: captured flags and C0/C2/C3, C1 0 and the
// TOP of that point; after the arithmetic core the x87 condition and sticky bits are not modelled.
namespace sgn::retail::portable_x87
{
namespace
{
using detail::SourceScenePowerRun;
std::uint32_t high_word(double value) noexcept
{
    return static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(value) >> 32);
}
std::uint16_t status(std::uint16_t captured, unsigned top) noexcept
{
    // FNSTSW after FLDENV of the captured word and exact moves: flags, C0, C2, C3 kept, C1 0,
    // B mirrors ES (bit 7), TOP of the current stack depth.
    return static_cast<std::uint16_t>((captured & 0x45ffu) | (captured & 0x80u) << 8 | (top & 7u) << 11);
}
std::uint32_t unwind(SourceScenePowerRun &r, std::uint16_t status_word, std::uint32_t frontier, std::uint32_t child,
                     std::uint32_t code) noexcept
{
    r.source_frontier = frontier;
    r.required_child = child;
    r.source_status = status_word; // power_host_unwind: FNSTSW before FLDENV of the entry state
    return code;
}
} // namespace

std::uint32_t scene_crt_power_462bb0(detail::SourceScenePowerRun *run) noexcept
{
    auto &r = *run;
    const auto *args = r.input;
    const std::uint16_t captured_control = args->control, captured_status = args->status;
    // NEW transport admission: captured TOP 6 (two operands). Entry status word: empty state.
    if ((captured_status & 0x3800) != 0x3000)
        return unwind(r, 0, 0x462bb0, 0x462bd2, 1);
    double exponent, base;
    if (!load_f80_exact(args, 0, exponent) || !load_f80_exact(args, 10, base))
        return unwind(r, 0, 0x462bb0, 0x462bd2, 1); // an 80-bit operand without binary64 form: not admitted
    // 462BB3..462BB8: base stored (popped), exponent stored (kept). Stack depth 1: TOP 7.
    r.argument_base = std::bit_cast<std::uint64_t>(base);
    r.argument_exponent = std::bit_cast<std::uint64_t>(exponent);
    r.source_saved_control = captured_control; // 462BD5 FSTCW
    if (captured_control != 0x027f)
    {
        r.source_temporary_control = static_cast<std::uint16_t>((captured_control & 0x0300u) | 0x007fu); // 466245
        return unwind(r, status(captured_status, 7), 0x462bd5, 0x466245, 1);
    }
    if ((high_word(exponent) & 0x7ff00000u) == 0x7ff00000u)
        return unwind(r, status(captured_status, 7), 0x462bf6, 0x462c99, 2);
    const auto base_high = high_word(base);
    if ((base_high & 0x7ff00000u) == 0x7ff00000u)
        return unwind(r, status(captured_status, 7), 0x466282, 0x466287, 2);
    // 466284: base loaded again, depth 2: TOP 6.
    if ((base_high & 0x7ff00000u) == 0 && ((base_high & 0xfffffu) | static_cast<std::uint32_t>(r.argument_base)) == 0)
        return unwind(r, status(captured_status, 6), 0x462d15, 0x462d1b, 2); // zero base (denormals go on)
    if (base_high & 0x80000000u)
        return unwind(r, status(captured_status, 6), 0x462c19, 0x462d80, 2); // negative base
    const double result = cr_pow(base, exponent); // decision A: replaces the x87 core
    // Result on the stack, depth 1: TOP 7.
    if (*r.actual_bypass_636528 == 0)
    {
        r.result_spill = std::bit_cast<std::uint64_t>(result); // 46631C FST QWORD
        const auto classification = high_word(result) & 0x7ff00000u;
        r.result_classification = classification;
        if (classification == 0)
            return unwind(r, status(captured_status, 7), 0x46632b, 0x46636a, 3);
        if (classification == 0x7ff00000u)
            return unwind(r, status(captured_status, 7), 0x466332, 0x466393, 3);
    }
    r.source_status = status(captured_status, 7); // power_return: FNSTSW, then FSTP TBYTE
    store_f80(&r.output, 0, result);
    return 0;
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the entry point src/source_scene_crt_power.cpp calls.
extern "C" std::uint32_t sgn_scene_crt_power_462bb0(sgn::retail::detail::SourceScenePowerRun *run)
{
    return sgn::retail::portable_x87::scene_crt_power_462bb0(run);
}
#endif
