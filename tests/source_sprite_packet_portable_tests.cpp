#include "sgn/source_sprite_packet_portable.hpp"
#include "support/x87_asm_interpreter.hpp"
#include <bit>
#include <cmath>
#include <iostream>
#include <random>

// NEW (porting macOS/Linux, Fase 2): differential test of
// src/source_sprite_packet_portable.cpp against src/source_sprite_packet_x64.asm.
// Everywhere: against the assembly text run by tests/support/x87_asm_interpreter.hpp.
// Windows x64 with MASM (SGN_TEST_SOURCE_ASM): also against the real assembly.
// Every non-NaN output must be bit-identical; NaN outputs are counted apart
// (sign/payload of a generated NaN is a host property, see the header).
#if defined(SGN_TEST_SOURCE_ASM)
struct SourceSpriteVertexInputs;
extern "C" void sgn_source_sprite_vertex_4346cd(const SourceSpriteVertexInputs *, void *) noexcept;
extern "C" void sgn_source_sprite_cross_43462f(const void *, const void *, void *) noexcept;
#endif

namespace {
using namespace sgn::retail::portable_x87;
using sgn::test::x87::AsmProcedure;
std::uint64_t cases{}, nan_cases{}, nan_payload_differences{};
std::mt19937_64 random_bits{0x5d4c0de43462full};
// cancelling: two mantissas and three exponents 60 bits apart. Products of equal
// magnitude and opposite sign cancel exactly next to terms more than 53 bits
// smaller, which the other order absorbs. That exposes summation order, which
// random inputs almost never do once a sum is rounded to binary32.
enum class Family { typical, finite_bits, signed_zero, infinite, cancelling };
float draw(Family family) {
    switch (family) {
    case Family::typical: return std::uniform_real_distribution<float>(-1000.0f, 1000.0f)(random_bits);
    case Family::finite_bits:
        for (;;) { const auto v = std::bit_cast<float>(static_cast<std::uint32_t>(random_bits())); if (std::isfinite(v)) return v; }
    case Family::signed_zero: { const auto r = random_bits() % 4; return r == 0 ? 0.0f : r == 1 ? -0.0f : std::uniform_real_distribution<float>(-2.0f, 2.0f)(random_bits); }
    case Family::infinite: { const auto r = random_bits() % 6; return r == 0 ? INFINITY : r == 1 ? -INFINITY : std::uniform_real_distribution<float>(-1e30f, 1e30f)(random_bits); }
    case Family::cancelling: {
        const float mantissa = random_bits() % 2 ? 1.0f : 1.5f;
        const float value = std::ldexp(mantissa, 30 * (static_cast<int>(random_bits() % 3) - 1));
        return random_bits() % 2 ? value : -value;
    }
    }
    return 0.0f;
}
template <std::size_t N> void fill(std::array<float, N> &values, Family family) { for (auto &v : values) v = draw(family); }
// Output words 0..2 must agree bit for bit (or both be NaN); word 3 must keep its sentinel.
void compare(const std::array<float, 4> &expected, const std::array<float, 4> &actual, const char *what) {
    bool nan = false;
    for (unsigned k = 0; k < 3; ++k) {
        const auto e = std::bit_cast<std::uint32_t>(expected[k]), a = std::bit_cast<std::uint32_t>(actual[k]);
        if (std::isnan(expected[k]) && std::isnan(actual[k])) { nan = true; nan_payload_differences += e != a; continue; }
        if (e != a) {
            std::cerr << what << " word " << k << ": expected 0x" << std::hex << e << " got 0x" << a << std::dec << " (case " << cases << ")\n";
            throw std::runtime_error("bit mismatch");
        }
    }
    if (std::bit_cast<std::uint32_t>(actual[3]) != 0xa5a5a5a5u) throw std::runtime_error(std::string(what) + ": W was written");
    nan_cases += nan; ++cases;
}
constexpr float sentinel_w() { return std::bit_cast<float>(0xa5a5a5a5u); }
}
int main(int argc, char **argv) try {
    if (argc != 2) throw std::runtime_error("usage: source_sprite_packet_portable_tests <src/source_sprite_packet_x64.asm>");
    const auto cross_asm = AsmProcedure::load(argv[1], "sgn_source_sprite_cross_43462f");
    const auto vertex_asm = AsmProcedure::load(argv[1], "sgn_source_sprite_vertex_4346cd");
    if (cross_asm.size() != 19 || vertex_asm.size() != 79) throw std::runtime_error("unexpected procedure length: the .asm changed");
    for (const auto family : {Family::typical, Family::finite_bits, Family::signed_zero, Family::infinite, Family::cancelling}) {
        for (unsigned n = 0; n < 50000; ++n) {
            std::array<float, 4> forward{}, up{};
            fill(forward, family); fill(up, family);
            std::array<float, 4> portable{0, 0, 0, sentinel_w()}, interpreted = portable;
            sprite_cross_43462f(forward.data(), up.data(), portable.data());
            cross_asm.run(reinterpret_cast<std::uint64_t>(forward.data()), reinterpret_cast<std::uint64_t>(up.data()),
                          reinterpret_cast<std::uint64_t>(interpreted.data()));
            compare(interpreted, portable, "cross portable/interpreted");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 4> native{0, 0, 0, sentinel_w()};
            sgn_source_sprite_cross_43462f(forward.data(), up.data(), native.data());
            compare(native, portable, "cross portable/native");
#endif
            std::array<float, 16> sprite{};
            std::array<float, 4> rectangle{}, right{};
            std::array<float, 12> matrix{};
            fill(sprite, family); fill(rectangle, family); fill(right, family); fill(matrix, family);
            const std::array<const void *, 6> inputs{sprite.data(), rectangle.data(), right.data(), up.data(), forward.data(), matrix.data()};
            std::array<float, 4> vertex{0, 0, 0, sentinel_w()}, vertex_interpreted = vertex;
            sprite_vertex_4346cd(inputs.data(), vertex.data());
            vertex_asm.run(reinterpret_cast<std::uint64_t>(inputs.data()), reinterpret_cast<std::uint64_t>(vertex_interpreted.data()));
            compare(vertex_interpreted, vertex, "vertex portable/interpreted");
#if defined(SGN_TEST_SOURCE_ASM)
            std::array<float, 4> vertex_native{0, 0, 0, sentinel_w()};
            sgn_source_sprite_vertex_4346cd(reinterpret_cast<const SourceSpriteVertexInputs *>(inputs.data()), vertex_native.data());
            compare(vertex_native, vertex, "vertex portable/native");
#endif
        }
    }
#if defined(SGN_TEST_SOURCE_ASM)
    const bool native = true;
#else
    const bool native = false;
#endif
    std::cout << "{\"passed\":true,\"comparisons\":" << cases << ",\"nan_comparisons\":" << nan_cases << ",\"nan_payload_differences\":" << nan_payload_differences
              << ",\"native_asm_compared\":" << (native ? "true" : "false") << "}\n";
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
