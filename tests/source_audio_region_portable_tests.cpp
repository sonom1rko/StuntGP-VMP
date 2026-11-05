#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"
#include <algorithm>
#include <vector>

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_audio_region_portable.cpp
// against src/source_audio_region_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere
// and, on Windows x64 with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" std::uint32_t sgn_source_audio_contains_4278a0(const void *, const void *) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    if (argc != 2) throw std::runtime_error("usage: source_audio_region_portable_tests <src/source_audio_region_x64.asm>");
    const auto contains = AsmProcedure::load(argv[1], "sgn_source_audio_contains_4278a0");
    Inputs in{0x4278a0427b3full};
    Tally tally;
    std::uint64_t inside = 0;
    const auto check = [&](const std::array<float, 16> &region, const std::array<float, 4> &camera) {
        const std::array<std::uint32_t, 1> o{sgn::retail::portable_x87::audio_contains_4278a0(region.data(), camera.data())},
            r{static_cast<std::uint32_t>(contains.run(address(region.data()), address(camera.data())))};
        tally.compare(r, o, {}, "audio contains 4278A0");
        inside += o[0];
#if defined(SGN_TEST_SOURCE_ASM)
        tally.compare(std::array<std::uint32_t, 1>{sgn_source_audio_contains_4278a0(region.data(), camera.data())}, o, {}, "audio contains native");
#endif
    };
    // Directed (search over special values): a sign test that reads -0 or a negative NaN, the
    // order of the local X sum, the unrounded local Z (overflow).
    const auto words = [](std::initializer_list<std::uint32_t> w) {
        std::vector<float> v;
        for (const auto x : w) v.push_back(std::bit_cast<float>(x));
        return v;
    };
    for (const auto &[region_words, camera_words] : std::initializer_list<std::pair<std::vector<float>, std::vector<float>>>{
             {words({0x3f000000u, 0xc0400000u, 0x40400000u, 0xc0400000u, 0xbf000000u, 0xff800000u, 0x00000000u, 0x40400000u,
                     0x3f800000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x7f800000u}),
              words({0xffc00000u, 0xbfd5321au, 0xc0000000u, 0x3fc00000u})},
             {words({0x407fd536u, 0xff800000u, 0xffc00000u, 0x3e40ce40u, 0x00000000u, 0xbfc00000u, 0xbfc00000u, 0x401b3e10u,
                     0xc0000000u, 0x3f000000u, 0x40000000u, 0xc0400000u, 0xbfc00000u, 0x7f800000u, 0x3f000000u, 0xbf800000u}),
              words({0x3f000000u, 0x00000000u, 0xc0000000u, 0x3f800000u})},
             {words({0x40000000u, 0xc0400000u, 0xffc00000u, 0x40000000u, 0x7f800000u, 0x40400000u, 0x7f800000u, 0x405a8398u,
                     0xc0000000u, 0xffc00000u, 0xbfc00000u, 0xbfc00000u, 0x80000000u, 0xbf800000u, 0xc0400000u, 0x80000000u}),
              words({0x7f800000u, 0x00000000u, 0xffc00000u, 0xff800000u})}}) {
        std::array<float, 16> region{};
        std::array<float, 4> camera{};
        std::copy(region_words.begin(), region_words.end(), region.begin());
        std::copy(camera_words.begin(), camera_words.end(), camera.begin());
        check(region, camera);
    }
    // Directed (exact constructions, no NaN): a point exactly on a face of corner 2.
    //  - Z: local Z 2^-24 + 2^-49 plus position 1 rounds once to 1 + 2^-23 (twice: to 1); the face is at 1 + 2^-23.
    //  - X: axes (1,1,0), (0,1,1) give local X = dz - dy + dx; dz = dy = 2^30 cancel exactly before dx = 2^-30
    //    is added (the other order loses dx); the face is at 2^-30.
    {
        const std::array<float, 16> region_z{0, 0, 1, 0, 2, 2, 0x1p-22f, 0, 1, 0, 0, 0, 0, 1, 0, 0x1p-49f};
        check(region_z, {0, 0x1p-24f, 1, 0});
        const std::array<float, 16> region_x{0, 0, 0, 0, 0x1p-29f, 0x1p34f, 0x1p34f, 0, 1, 1, 0, 0, 0, 1, 1, 0};
        check(region_x, {0x1p-30f, 0x1p30f, 0x1p30f, 0});
    }
    const auto uniform = [&](float a, float b) { return a + (b - a) * float(in.next() % 1000000) / 1e6f; };
    for (const auto family : all_families)
        for (unsigned n = 0; n < 40000; ++n) {
            std::array<float, 16> region{};
            std::array<float, 4> camera{};
            if (n % 2) { in.fill(region, family); in.fill(camera, family); }
            else {
                // Position, half extents 1..50, orthonormal axes from a rotation about Y, camera within twice the box.
                for (unsigned k = 0; k < 3; ++k) region[k] = uniform(-500, 500);
                region[3] = in.draw(family);
                for (unsigned k = 4; k < 7; ++k) region[k] = uniform(1, 100);
                const float angle = uniform(0, 6.2831853f), c = std::cos(angle), s = std::sin(angle);
                const std::array<float, 8> axes{c, 0.0f, -s, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
                for (unsigned k = 0; k < 8; ++k) region[8 + k] = axes[k];
                if (n % 6 == 0) region[8 + in.next() % 8] = in.draw(family);
                for (unsigned k = 0; k < 3; ++k) camera[k] = region[k] + uniform(-1, 1) * region[4 + k];
                if (n % 10 == 0) camera[in.next() % 3] = region[in.next() % 3]; // on a face or the centre
            }
            check(region, camera);
        }
    std::cout << "{\"inside\":" << inside << "}\n";
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
