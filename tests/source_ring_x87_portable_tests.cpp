#include "sgn/source_ring_x87_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include <functional>
#include <tuple>

// NEW (porting macOS/Linux, Fase 2): differential test of the software x87 unit of
// src/source_ring_x87_portable.cpp against the 28 leaves of src/source_ring_x87_x64.asm, run by
// tests/support/x87_asm_interpreter.hpp on a persistent session and, on Windows x64 with MASM
// (SGN_TEST_SOURCE_ASM), also on the host x87 unit. Random sequences stay within the valid stack
// depth (the interpreter rejects stack faults); faults have directed cases with the values the
// Intel SDM gives for masked exceptions.
namespace {
using namespace sgn::test::x87;
namespace px = sgn::retail::portable_x87;
using sgn::retail::RingX87Op;
constexpr std::array<const char *, 28> names{"fld32", "fst32", "fstp32", "fadd32", "fsub32", "fmul32", "fdivr32",
                                             "fcom32", "fcomp32", "fld0", "fld2", "fld3", "mul1", "mul3",
                                             "mul4", "addp", "pop3", "pop0", "sqrt", "chs", "abs",
                                             "sub1", "div1", "exchange", "sw", "cw", "load_cw", "fistp64"};
// Depth needed before the op, and change of depth.
struct Shape { unsigned need; int delta; };
constexpr std::array<Shape, 28> shapes{{{0, 1}, {1, 0}, {1, -1}, {1, 0}, {1, 0}, {1, 0}, {1, 0}, {1, 0}, {1, -1},
                                        {1, 1}, {3, 1}, {4, 1}, {2, 0}, {4, 0}, {5, 0}, {2, -1}, {4, -1}, {1, -1},
                                        {1, 0}, {1, 0}, {1, 0}, {2, 0}, {2, 0}, {2, 0}, {0, 0}, {0, 0}, {0, 0}, {1, -1}}};
bool slot_has_float(RingX87Op op) {
    return op == RingX87Op::fst32 || op == RingX87Op::fstp32;
}
}
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" {
std::uint64_t sgn_ring_x87n_fld32(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fst32(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_fstp32(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fadd32(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_fsub32(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fmul32(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_fdivr32(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fcom32(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_fcomp32(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fld0(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_fld2(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fld3(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_mul1(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_mul3(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_mul4(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_addp(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_pop3(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_pop0(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_sqrt(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_chs(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_abs(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_sub1(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_div1(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_exchange(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_sw(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_cw(std::uint64_t) noexcept;
std::uint64_t sgn_ring_x87n_load_cw(std::uint64_t) noexcept; std::uint64_t sgn_ring_x87n_fistp64(std::uint64_t) noexcept;
}
constexpr std::array<std::uint64_t (*)(std::uint64_t) noexcept, 28> native_leaf{
    sgn_ring_x87n_fld32, sgn_ring_x87n_fst32, sgn_ring_x87n_fstp32, sgn_ring_x87n_fadd32, sgn_ring_x87n_fsub32,
    sgn_ring_x87n_fmul32, sgn_ring_x87n_fdivr32, sgn_ring_x87n_fcom32, sgn_ring_x87n_fcomp32, sgn_ring_x87n_fld0,
    sgn_ring_x87n_fld2, sgn_ring_x87n_fld3, sgn_ring_x87n_mul1, sgn_ring_x87n_mul3, sgn_ring_x87n_mul4,
    sgn_ring_x87n_addp, sgn_ring_x87n_pop3, sgn_ring_x87n_pop0, sgn_ring_x87n_sqrt, sgn_ring_x87n_chs,
    sgn_ring_x87n_abs, sgn_ring_x87n_sub1, sgn_ring_x87n_div1, sgn_ring_x87n_exchange, sgn_ring_x87n_sw,
    sgn_ring_x87n_cw, sgn_ring_x87n_load_cw, sgn_ring_x87n_fistp64};
constexpr bool native = true;
#else
constexpr bool native = false;
#endif

int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_ring_x87_portable_tests <src/source_ring_x87_x64.asm>");
    std::vector<AsmProcedure> leaf;
    for (const auto *name : names)
        leaf.push_back(AsmProcedure::load(argv[1], std::string("sgn_ring_x87n_") + name));
    Inputs in{0x41ef9044eda0ull};
    for (const auto bits : {0x3f800000u, 0x43800000u, 0x42c80000u, 0x3f000000u, 0x4b000000u, 0x5f000000u, 0xdf000000u})
        in.add_boundary(std::bit_cast<float>(bits));
    Tally tally;
    Tally host; // model against the host x87 unit (Windows): NaN payloads counted apart
    std::uint64_t sequences = 0, ops = 0;

    // Each step: the model, the interpreted assembly and (Windows) the host x87 unit.
    struct Step { RingX87Op op; std::uint64_t slot; };
    const auto sw_mask = [](RingX87Op op, std::uint64_t r) {
        return op == RingX87Op::sw ? (r & ~0xffffull) | (r & 0x7d00u) : r; // C0 C2 TOP C3 (see the model)
    };
    const auto compare_result = [&](Tally &t, RingX87Op op, std::uint64_t expected, std::uint64_t actual, const char *what) {
        const std::array<std::uint64_t, 1> e{sw_mask(op, expected)}, a{sw_mask(op, actual)};
        if (slot_has_float(op)) t.compare(e, a, {0}, what);
        else t.compare(e, a, {}, what);
    };
    const auto compare_stack = [&](const AsmProcedure::Session &session) {
        const auto &unit = px::ring_x87_state();
        unsigned depth = 0;
        for (unsigned k = 0; k < 8; ++k) depth += unit.valid >> k & 1u;
        std::vector<std::uint64_t> e, a;
        e.push_back(session.depth());
        a.push_back(depth);
        e.push_back(session.control());
        a.push_back(unit.control);
        for (unsigned k = 0; k < session.depth() && k < depth; ++k) {
            const double ev = session.st(k), av = unit.physical[(unit.top + k) & 7u];
            const bool both_nan = std::isnan(ev) && std::isnan(av);
            e.push_back(both_nan ? 0 : std::bit_cast<std::uint64_t>(ev));
            a.push_back(both_nan ? 0 : std::bit_cast<std::uint64_t>(av));
        }
        tally.compare(std::span(reinterpret_cast<const std::uint8_t *>(e.data()), e.size() * 8),
                      std::span(reinterpret_cast<const std::uint8_t *>(a.data()), a.size() * 8), {}, "stack");
    };

    for (const auto family : all_families) {
        for (unsigned n = 0; n < 12000; ++n) {
            AsmProcedure::Session session;
            px::ring_x87_state() = {};
            unsigned depth = 0;
            // fld 0; fcomp 0: C0/C2/C3 known everywhere (the host unit keeps them across sequences).
            std::vector<Step> steps{{RingX87Op::fld32, 0}, {RingX87Op::fcomp32, 0}};
            const unsigned length = 6 + static_cast<unsigned>(in.next() % 40);
            while (steps.size() < length || depth) {
                const bool draining = steps.size() >= length;
                auto op = static_cast<RingX87Op>(in.next() % 29); // 28 = ftol pattern
                if (draining) op = in.next() % 2 ? RingX87Op::fstp32 : RingX87Op::fistp64;
                if (static_cast<unsigned>(op) == 28) {
                    if (depth == 0) continue;
                    steps.push_back({RingX87Op::cw, in.next()});
                    steps.push_back({RingX87Op::load_cw, 1}); // captured CW with a random RC (below)
                    steps.push_back({RingX87Op::fistp64, in.next()});
                    steps.push_back({RingX87Op::load_cw, 2}); // captured CW restored
                    --depth;
                    continue;
                }
                if (op == RingX87Op::load_cw) continue; // only through the ftol pattern
                const auto shape = shapes[static_cast<unsigned>(op)];
                if (depth < shape.need || static_cast<int>(depth) + shape.delta > 8) continue;
                const std::uint64_t high = in.next() & 0xffffffff00000000ull;
                steps.push_back({op, high | std::bit_cast<std::uint32_t>(in.draw(family))});
                depth = static_cast<unsigned>(static_cast<int>(depth) + shape.delta);
            }
            std::uint64_t captured_cw = 0;
            for (std::size_t k = 0; k < steps.size(); ++k) {
                auto [op, slot] = steps[k];
                if (op == RingX87Op::load_cw)
                    slot = slot == 1 ? (captured_cw | (in.next() % 4) << 10) : captured_cw;
                const auto ours = px::ring_x87_op(op, slot);
                const auto reference = leaf[static_cast<unsigned>(op)].run(session, slot);
                compare_result(tally, op, reference, ours, names[static_cast<unsigned>(op)]);
                compare_stack(session);
#if defined(SGN_TEST_SOURCE_ASM)
                compare_result(host, op, native_leaf[static_cast<unsigned>(op)](slot), ours, "native");
#endif
                if (op == RingX87Op::cw) captured_cw = static_cast<std::uint16_t>(ours);
                ++ops;
            }
            ++sequences;
        }
    }

    // Directed stack faults (masked): values from the Intel SDM, the same on the host x87 unit.
    const auto expect = [&](RingX87Op op, std::uint64_t slot, std::uint64_t expected, const char *what) {
        const auto ours = px::ring_x87_op(op, slot);
        const std::array<std::uint64_t, 1> e{expected}, a{sw_mask(op, ours)};
        tally.compare(e, a, {}, what);
#if defined(SGN_TEST_SOURCE_ASM)
        const std::array<std::uint64_t, 1> r{sw_mask(op, native_leaf[static_cast<unsigned>(op)](slot))};
        host.compare(e, r, {}, what);
#endif
    };
    px::ring_x87_state() = {};
    expect(RingX87Op::fst32, 0, 0xffc00000u, "fst of empty ST0");
    expect(RingX87Op::fcom32, 0x3f800000u, 0x3f800000u, "fcom of empty ST0");
    expect(RingX87Op::sw, 0, 0x4500u, "unordered after empty fcom");
    expect(RingX87Op::fistp64, 0, 0x8000000000000000ull, "fistp of empty ST0");
    expect(RingX87Op::sw, 0, 0x4d00u, "TOP advanced by the empty pop");
    for (unsigned k = 0; k < 7; ++k) expect(RingX87Op::pop0, 0, 0, "pop of empty");
    expect(RingX87Op::sw, 0, 0x4500u, "TOP back to 0");
    for (unsigned k = 0; k < 8; ++k) expect(RingX87Op::fld32, 0x3f800000u, 0x3f800000u, "fill");
    expect(RingX87Op::fld32, 0x40000000u, 0x40000000u, "overflowing load");
    expect(RingX87Op::fst32, 0, 0xffc00000u, "indefinite after overflow");
    expect(RingX87Op::sw, 0, 0x7d00u & (0x4500u | 7u << 11), "TOP 7 after nine loads");
    for (unsigned k = 0; k < 8; ++k) expect(RingX87Op::fstp32, 0, k == 0 ? 0xffc00000u : 0x3f800000u, "drain");
    expect(RingX87Op::pop0, 0, 0, "TOP 7 -> 0: the overflow lost one load");
    expect(RingX87Op::fld32, 0x7f800000u, 0x7f800000u, "inf");
    expect(RingX87Op::fsub32, 0x7f800000u, 0x7f800000u, "inf - inf");
    expect(RingX87Op::fstp32, 0, 0xffc00000u, "invalid gives the indefinite");
    expect(RingX87Op::fld32, 0xbf800000u, 0xbf800000u, "-1");
    expect(RingX87Op::sqrt, 0, 0, "sqrt(-1)");
    expect(RingX87Op::fstp32, 0, 0xffc00000u, "sqrt of a negative gives the indefinite");
    expect(RingX87Op::fld32, 0x7fa00001u, 0x7fa00001u, "signalling NaN");
    expect(RingX87Op::fstp32, 0, 0x7fe00001u, "loaded quiet with its payload");
    expect(RingX87Op::fld32, 0x7fc00001u, 0x7fc00001u, "NaN 1");
    expect(RingX87Op::fadd32, 0x7fc00002u, 0x7fc00002u, "+ NaN 2");
    expect(RingX87Op::fstp32, 0, 0x7fc00002u, "larger significand");
    expect(RingX87Op::fld32, 0x7fc00003u, 0x7fc00003u, "NaN 3");
    expect(RingX87Op::fadd32, 0x7fc00002u, 0x7fc00002u, "+ NaN 2");
    expect(RingX87Op::fstp32, 0, 0x7fc00003u, "larger significand (destination)");
    // FXCH with an empty ST(0): FSTP ST(3) leaves A below two empty registers, an empty pop
    // moves TOP onto the first of them.
    expect(RingX87Op::fld32, 0x40400000u, 0x40400000u, "A = 3");
    expect(RingX87Op::pop3, 0, 0, "A into ST(3), pop");
    expect(RingX87Op::pop0, 0, 0, "empty pop");
    expect(RingX87Op::exchange, 0, 0, "fxch with an empty ST(0)");
    expect(RingX87Op::fstp32, 0, 0x40400000u, "A in ST(0)");
    expect(RingX87Op::fstp32, 0, 0xffc00000u, "indefinite in ST(1)");
    for (unsigned k = 0; k < 5; ++k) expect(RingX87Op::pop0, 0, 0, "TOP 3 -> 0");
    // ...and with an empty ST(1).
    expect(RingX87Op::fld32, 0x40400000u, 0x40400000u, "A = 3");
    expect(RingX87Op::exchange, 0, 0, "fxch with an empty ST(1)");
    expect(RingX87Op::fstp32, 0, 0xffc00000u, "indefinite in ST(0)");
    expect(RingX87Op::fstp32, 0, 0x40400000u, "A in ST(1)");
    for (unsigned k = 0; k < 7; ++k) expect(RingX87Op::pop0, 0, 0, "TOP 1 -> 0");
    expect(RingX87Op::sw, 0, 0x4500u, "balanced, TOP 0");
    // Two NaNs with equal significands: the model keeps the destination (unverified, decision B).
    // NaN-tolerant on purpose: on Windows the host count shows whether the x87 agrees.
    for (const auto &[first, second, divide] : std::initializer_list<std::tuple<std::uint32_t, std::uint32_t, bool>>{
             {0xffc00000u, 0x7fc00000u, false}, {0x7fc00000u, 0xffc00000u, false}, {0xffc00000u, 0x7fc00000u, true}}) {
        px::ring_x87_op(RingX87Op::fld32, first);
        px::ring_x87_op(divide ? RingX87Op::fdivr32 : RingX87Op::fadd32, second);
        const std::array<std::uint32_t, 1> o{static_cast<std::uint32_t>(px::ring_x87_op(RingX87Op::fstp32, 0))};
        tally.compare(std::array<std::uint32_t, 1>{first}, o, {}, "equal significands: destination");
#if defined(SGN_TEST_SOURCE_ASM)
        native_leaf[static_cast<unsigned>(RingX87Op::fld32)](first);
        native_leaf[static_cast<unsigned>(divide ? RingX87Op::fdivr32 : RingX87Op::fadd32)](second);
        const std::array<std::uint32_t, 1> r{static_cast<std::uint32_t>(native_leaf[static_cast<unsigned>(RingX87Op::fstp32)](0))};
        host.compare(r, o, {0}, "equal significands, host");
#endif
    }
    std::cout << "{\"sequences\":" << sequences << ",\"ops\":" << ops << "}\n";
    tally.report(native);
    if (native) {
        std::cout << "host x87 unit: ";
        host.report(native);
    }
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
