#include "sgn/source_menu_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_menu_fill_portable.cpp against
// src/source_menu_fill_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t source_menu_fill_alpha_x87(std::uint32_t bits);
extern "C" void source_menu_fill_geometry_x87(std::uint32_t *, const std::uint32_t *, std::uint32_t);
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_menu_fill_portable_tests <src/source_menu_fill_x64.asm>");
    const auto alpha = AsmProcedure::load(argv[1], "source_menu_fill_alpha_x87"), geometry = AsmProcedure::load(argv[1], "source_menu_fill_geometry_x87");
    Inputs in{0x43938043d7b0ull};
    in.add_boundary(1.0f / 255.0f);
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 80000; ++n) {
            const auto bits = std::bit_cast<std::uint32_t>(in.draw(family));
            const std::array<std::uint32_t, 1> ao{px::menu_fill_alpha(bits)}, ar{static_cast<std::uint32_t>(alpha.run(bits))};
            tally.compare(ar, ao, {}, "fill alpha");
            std::array<float, 4> rectangle{};
            in.fill(rectangle, family);
            if (n % 16 == 0) // signalling NaNs: the first two words are raw DWORD moves, not FLD/FSTP
                rectangle[n % 32 == 0 ? 0 : 1] = std::bit_cast<float>(0x7fa00001u);
            const auto r = in.next();
            const auto row = r % 2 ? static_cast<std::uint32_t>(r >> 32) : static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 16);
            std::array<float, 10> start{};
            in.fill(start, family);
            auto ours = start, reference = start;
            px::menu_fill_geometry(reinterpret_cast<std::uint32_t *>(ours.data()), reinterpret_cast<const std::uint32_t *>(rectangle.data()), row);
            geometry.run(address(reference.data()), address(rectangle.data()), row);
            tally.compare(reference, ours, {0, 3, 4, 5, 6, 7, 8, 9}, "fill geometry"); // words 1, 2: raw moves, compared strictly
#if defined(SGN_TEST_SOURCE_ASM)
            tally.compare(std::array<std::uint32_t, 1>{source_menu_fill_alpha_x87(bits)}, ao, {}, "fill alpha native");
            auto real = start;
            source_menu_fill_geometry_x87(reinterpret_cast<std::uint32_t *>(real.data()), reinterpret_cast<const std::uint32_t *>(rectangle.data()), row);
            tally.compare(real, ours, {0, 3, 4, 5, 6, 7, 8, 9}, "fill geometry native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
