#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_scene_lights_portable.cpp against
// src/source_scene_lights_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_light_record_42d756(void *) noexcept;
extern "C" void sgn_source_light_ambient_42d7e0(void *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_scene_lights_portable_tests <src/source_scene_lights_x64.asm>");
    const auto record = AsmProcedure::load(argv[1], "sgn_source_light_record_42d756"), ambient = AsmProcedure::load(argv[1], "sgn_source_light_ambient_42d7e0");
    Inputs in{0x42d75642d7e0ull};
    in.add_boundary(255.0f);
    Tally tally;
    for (const auto family : all_families)
        for (unsigned n = 0; n < 80000; ++n) {
            std::array<float, 0x84 / 4> start{};
            in.fill(start, family);
            auto *words = reinterpret_cast<std::uint32_t *>(start.data());
            words[0] = n % 3 == 0 ? 1 : static_cast<std::uint32_t>(in.next() % 3);
            words[1] = n % 3 == 0 ? 1 : static_cast<std::uint32_t>(in.next() % 3);
            auto ours = start, reference = start;
            px::light_record_42d756(ours.data());
            record.run(address(reference.data()));
            tally.compare(reference, ours, {2, 26, 27, 28}, "light record 42D756");
            std::array<float, 10> a_start{};
            in.fill(a_start, family);
            auto a_ours = a_start, a_reference = a_start;
            px::light_ambient_42d7e0(a_ours.data());
            ambient.run(address(a_reference.data()));
            tally.compare(a_reference, a_ours, {0, 1, 2, 3, 4, 5, 6}, "light ambient 42D7E0");
#if defined(SGN_TEST_SOURCE_ASM)
            auto real = start, a_real = a_start;
            sgn_source_light_record_42d756(real.data());
            sgn_source_light_ambient_42d7e0(a_real.data());
            tally.compare(real, ours, {2, 26, 27, 28}, "light record native");
            tally.compare(a_real, a_ours, {0, 1, 2, 3, 4, 5, 6}, "light ambient native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
