#include "sgn/source_leaves_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include "support/x87_differential.hpp"

// NEW (porting macOS/Linux, Fase 2): differential test of src/source_world_submission_portable.cpp against
// src/source_world_submission_x64.asm, run by tests/support/x87_asm_interpreter.hpp everywhere and, on Windows x64
// with MASM (SGN_TEST_SOURCE_ASM), also against the real assembly.
#if defined(SGN_TEST_SOURCE_ASM)
extern "C" void sgn_source_submit_sky_4333e9(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_opaque_4335e8(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_specular_4337fc(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_multi_433dd3(void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_alpha_433b07(void *, const void *, const void *, const void *, std::uint32_t, std::uint32_t) noexcept;
constexpr bool native = true;
#else
constexpr bool native = false;
#endif
int main(int argc, char **argv) try {
    using namespace sgn::test::x87;
    namespace px = sgn::retail::portable_x87;
    if (argc != 2) throw std::runtime_error("usage: source_world_submission_portable_tests <src/source_world_submission_x64.asm>");
    using Four = void (*)(void *, const void *, const void *, const void *) noexcept;
    struct Leaf { const char *name; Four ours; Four real; };
#if defined(SGN_TEST_SOURCE_ASM)
    const std::array<Leaf, 3> leaves{{{"sgn_source_submit_sky_4333e9", px::submit_sky_4333e9, sgn_source_submit_sky_4333e9},
                                      {"sgn_source_submit_opaque_4335e8", px::submit_opaque_4335e8, sgn_source_submit_opaque_4335e8},
                                      {"sgn_source_submit_specular_4337fc", px::submit_specular_4337fc, sgn_source_submit_specular_4337fc}}};
#else
    const std::array<Leaf, 3> leaves{{{"sgn_source_submit_sky_4333e9", px::submit_sky_4333e9, nullptr},
                                      {"sgn_source_submit_opaque_4335e8", px::submit_opaque_4335e8, nullptr},
                                      {"sgn_source_submit_specular_4337fc", px::submit_specular_4337fc, nullptr}}};
#endif
    const auto multi = AsmProcedure::load(argv[1], "sgn_source_submit_multi_433dd3"), alpha = AsmProcedure::load(argv[1], "sgn_source_submit_alpha_433b07");
    Inputs in{0x4333e9433b07ull};
    Tally tally;
    // Every word is raw except the U/V sums (words 6 and 7): compared strictly, signalling NaNs included.
    const auto words = [&](auto &a, Family family) {
        in.fill(a, family);
        if (in.next() % 8 == 0) a[in.next() % a.size()] = std::bit_cast<float>(0x7fa00001u);
    };
    for (const auto &leaf : leaves) {
        const auto procedure = AsmProcedure::load(argv[1], leaf.name);
        for (const auto family : all_families)
            for (unsigned n = 0; n < 40000; ++n) {
                std::array<float, 4> attribute{}, uv{};
                std::array<float, 8> vertex{};
                std::array<float, 10> start{};
                words(attribute, family); words(uv, family); words(vertex, family); words(start, family);
                auto ours = start, reference = start;
                leaf.ours(ours.data(), attribute.data(), vertex.data(), uv.data());
                procedure.run(address(reference.data()), address(attribute.data()), address(vertex.data()), address(uv.data()));
                tally.compare(reference, ours, {6, 7}, leaf.name);
                if (leaf.real) {
                    auto real = start;
                    leaf.real(real.data(), attribute.data(), vertex.data(), uv.data());
                    tally.compare(real, ours, {6, 7}, leaf.name);
                }
            }
    }
    for (const auto family : all_families)
        for (unsigned n = 0; n < 40000; ++n) {
            std::array<float, 4> attribute{}, uv{};
            std::array<float, 8> vertex{};
            std::array<float, 10> start{};
            words(attribute, family); words(uv, family); words(vertex, family); words(start, family);
            auto ours = start, reference = start;
            px::submit_multi_433dd3(ours.data(), attribute.data(), vertex.data());
            multi.run(address(reference.data()), address(attribute.data()), address(vertex.data()));
            tally.compare(reference, ours, {}, "submit multi 433DD3");
            const std::uint32_t mode = n % 2 ? 0x50 : static_cast<std::uint32_t>(in.next()), header = static_cast<std::uint32_t>(in.next()) & 0xff000000u;
            auto a_ours = start, a_reference = start;
            px::submit_alpha_433b07(a_ours.data(), attribute.data(), vertex.data(), uv.data(), mode, header);
            alpha.run({address(a_reference.data()), address(attribute.data()), address(vertex.data()), address(uv.data()), mode, header});
            tally.compare(a_reference, a_ours, {6, 7}, "submit alpha 433B07");
#if defined(SGN_TEST_SOURCE_ASM)
            auto real = start, a_real = start;
            sgn_source_submit_multi_433dd3(real.data(), attribute.data(), vertex.data());
            sgn_source_submit_alpha_433b07(a_real.data(), attribute.data(), vertex.data(), uv.data(), mode, header);
            tally.compare(real, ours, {}, "submit multi native");
            tally.compare(a_real, a_ours, {6, 7}, "submit alpha native");
#endif
        }
    tally.report(native);
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
