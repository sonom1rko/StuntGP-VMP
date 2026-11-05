#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_camera_store_portable.cpp against
// src/source_camera_store_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows
// x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_camera_store_4349a2(const std::uint64_t *, float *);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
using namespace sgn::test::x87;
// binary64 operands: every family widened, plus raw binary64 patterns (finite, subnormal,
// out of binary32 range, NaN) and values one half binary32 ulp off.
std::uint64_t binary64(Inputs &in, Family family) {
    const auto r = in.next();
    switch (r % 4) {
    case 0: return std::bit_cast<std::uint64_t>(double(in.draw(family)));
    case 1: return in.next();
    case 2: { const float f = in.draw(family); return std::bit_cast<std::uint64_t>(double(f)) + 0x0000000010000000ull - (r >> 8) % 3; }
    default: return std::bit_cast<std::uint64_t>(double(in.draw(family)) * 0x1p100 * ((r >> 8) % 2 ? 1.0 : 0x1p-250));
    }
}
int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_camera_store_portable_tests <src/source_camera_store_x64.asm>");
    const auto store = AsmProcedure::load(argv[1], "sgn_source_camera_store_4349a2");
    Inputs in{0x4349a2445773ull};
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 100000; ++n) {
            const auto value = binary64(in, family);
            std::array<float, 1> ours{in.draw(Family::finite_bits)}, reference = ours;
            sgn::retail::portable_x87::camera_store_4349a2(&value, ours.data());
            store.run(address(&value), address(reference.data()));
            tally.compare_all_float(reference, ours, "camera store 4349A2");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 1> real{};
            sgn_source_camera_store_4349a2(&value, real.data());
            sgn::retail::portable_x87::camera_store_4349a2(&value, ours.data());
            tally.compare_all_float(real, ours, "camera store native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
