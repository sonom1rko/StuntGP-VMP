#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_music_buffer_size_portable.cpp against
// src/source_music_buffer_size_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    using sgn::retail::SourceMusicBufferSizeFields;
    if (argc != 2) throw std::runtime_error("usage: source_music_buffer_size_portable_tests <src/source_music_buffer_size_x64.asm>");
    const auto size = AsmProcedure::load(argv[1], "source_music_buffer_size_x64");
    Inputs in{0x45fe6d45ff2aull};
    Tally tally;
    // Directed (exact constructions): capacity equal to the smaller of R/(1000/P) and R*P/1000
    // (they differ by one), capacity equal to the requirement after 32-bit wraparound.
    for (const auto &[period, rate, multiplier, shift] : std::initializer_list<std::array<std::uint32_t, 4>>{
             {3501u, 1000u, 0x762a43b7u, 0u}, {3496u, 266625u, 0xe247d9afu, 0u}, {0xecd2ef2au, 0xf0efe482u, 7u, 9u}}) {
        const std::array<std::uint32_t, 3> inputs{period, rate, multiplier};
        std::array<std::uint32_t, 4> ours{}, reference{};
        SourceMusicBufferSizeFields o{&inputs[0], &inputs[1], &inputs[2], &ours[0], &ours[1], &ours[2], &ours[3], shift},
            f{&inputs[0], &inputs[1], &inputs[2], &reference[0], &reference[1], &reference[2], &reference[3], shift};
        const std::array<std::uint32_t, 1> ro{sgn::retail::portable_x87::music_buffer_size(&o)}, rr{static_cast<std::uint32_t>(size.run(address(&f)))};
        tally.compare(rr, ro, {}, "music buffer size, constructed");
        tally.compare(reference, ours, {}, "music buffer size fields, constructed");
    }
    // Directed: quarter_period aliasing period (45FEFD reloads the period after the quarter store).
    for (const std::uint32_t period : {1000u, 3501u, 0xffffffffu}) {
        std::array<std::uint32_t, 2> ours_in{period, 176400u}, reference_in = ours_in;
        const std::uint32_t multiplier = 4;
        std::array<std::uint32_t, 3> ours{}, reference{};
        SourceMusicBufferSizeFields o{&ours_in[0], &ours_in[1], &multiplier, &ours_in[0], &ours[0], &ours[1], &ours[2], 9},
            f{&reference_in[0], &reference_in[1], &multiplier, &reference_in[0], &reference[0], &reference[1], &reference[2], 9};
        const std::array<std::uint32_t, 1> ro{sgn::retail::portable_x87::music_buffer_size(&o)}, rr{static_cast<std::uint32_t>(size.run(address(&f)))};
        tally.compare(rr, ro, {}, "music buffer size, aliased");
        tally.compare(reference, ours, {}, "music fields, aliased");
        tally.compare(reference_in, ours_in, {}, "music period, aliased");
    }
    for (unsigned n = 0; n < 400000; ++n) {
        const auto r = in.next();
        // Realistic streams (byte rates of PCM formats, periods in ms) and raw 32-bit words.
        const std::array<std::uint32_t, 4> rates{11025u * 2, 22050u * 4, 44100u * 4, 48000u * 4};
        const std::array<std::uint32_t, 3> inputs{
            r % 4 ? static_cast<std::uint32_t>(in.next() % 5000) : static_cast<std::uint32_t>(in.next()),
            r % 3 ? rates[in.next() % 4] : static_cast<std::uint32_t>(in.next()),
            r % 5 ? static_cast<std::uint32_t>(1 + in.next() % 8) : static_cast<std::uint32_t>(in.next())};
        const auto shift = r % 2 ? static_cast<std::uint32_t>(9 + in.next() % 4) : static_cast<std::uint32_t>(in.next());
        std::array<std::uint32_t, 4> ours{}, reference{};
        for (unsigned k = 0; k < 4; ++k) ours[k] = reference[k] = static_cast<std::uint32_t>(in.next());
        SourceMusicBufferSizeFields o{&inputs[0], &inputs[1], &inputs[2], &ours[0], &ours[1], &ours[2], &ours[3], shift},
            f{&inputs[0], &inputs[1], &inputs[2], &reference[0], &reference[1], &reference[2], &reference[3], shift};
        const std::array<std::uint32_t, 1> ro{sgn::retail::portable_x87::music_buffer_size(&o)},
            rr{static_cast<std::uint32_t>(size.run(address(&f)))};
        tally.compare(rr, ro, {}, "music buffer size result");
        tally.compare(reference, ours, {}, "music buffer size fields");
#if defined(SGN_TEST_SOURCE_ASM)
        std::array<std::uint32_t, 4> real{};
        for (unsigned k = 0; k < 4; ++k) real[k] = ours[k];
        SourceMusicBufferSizeFields x{&inputs[0], &inputs[1], &inputs[2], &real[0], &real[1], &real[2], &real[3], shift};
        // Rerun ours from the same start for the native comparison.
        std::array<std::uint32_t, 4> again = real;
        SourceMusicBufferSizeFields y{&inputs[0], &inputs[1], &inputs[2], &again[0], &again[1], &again[2], &again[3], shift};
        tally.compare(std::array<std::uint32_t, 1>{sgn::retail::source_music_buffer_size_x64(&x)},
                      std::array<std::uint32_t, 1>{sgn::retail::portable_x87::music_buffer_size(&y)}, {}, "music native result");
        tally.compare(real, again, {}, "music native fields");
#endif
    }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
