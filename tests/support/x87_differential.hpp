#pragma once
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// NEW test support (porting macOS/Linux, Fase 2): shared input families and the
// bit comparison used by the differential tests of the src/*_x64.asm ports.
namespace sgn::test::x87
{
// typical: everyday magnitudes. finite_bits: every finite binary32 pattern,
// including subnormals and values that overflow when stored. signed_zero and
// infinite: sign and special-value paths. cancelling: two mantissas and three
// exponents 60 bits apart, so equal products of opposite sign cancel exactly
// next to terms more than 53 bits smaller; that exposes summation order, which
// random inputs almost never do once a sum is rounded to binary32.
// boundary: the constants a branch compares with (added per test with
// add_boundary), their neighbours one ulp apart, and 0, -0, +-1, +-inf and NaN,
// so that equality and unordered branches really run. The only NaN used is the
// host's default NaN (the one inf-inf generates): when two NaN operands meet,
// which one propagates depends on the hardware and on the operand order the
// compiler picks for commutative operations, so distinct NaN inputs would make
// even integers derived from NaN sign bits (clip masks) compiler-dependent. On
// x86 that NaN is 0xFFC00000, the x87 indefinite, so Windows compares exactly.
enum class Family
{
    typical,
    finite_bits,
    signed_zero,
    infinite,
    cancelling,
    boundary
};
inline constexpr std::initializer_list<Family> all_families{Family::typical,  Family::finite_bits,
                                                           Family::signed_zero, Family::infinite,
                                                           Family::cancelling, Family::boundary};
class Inputs
{
    std::mt19937_64 bits_;
    std::vector<float> boundary_{0.0f, -0.0f, 1.0f, -1.0f, INFINITY, -INFINITY, host_default_nan()};

  public:
    explicit Inputs(std::uint64_t seed) : bits_(seed) {}
    static float host_default_nan()
    {
        volatile float infinity = INFINITY;
        return infinity - infinity;
    }
    // A branch constant of the procedure under test, with its binary32 neighbours.
    void add_boundary(float value)
    {
        boundary_.push_back(value);
        boundary_.push_back(std::nextafter(value, INFINITY));
        boundary_.push_back(std::nextafter(value, -INFINITY));
    }
    std::uint64_t next() { return bits_(); }
    float draw(Family family)
    {
        switch (family)
        {
        case Family::typical: return std::uniform_real_distribution<float>(-1000.0f, 1000.0f)(bits_);
        case Family::finite_bits:
            for (;;)
            {
                const auto v = std::bit_cast<float>(static_cast<std::uint32_t>(bits_()));
                if (std::isfinite(v))
                    return v;
            }
        case Family::signed_zero: {
            const auto r = bits_() % 4;
            return r == 0 ? 0.0f : r == 1 ? -0.0f : std::uniform_real_distribution<float>(-2.0f, 2.0f)(bits_);
        }
        case Family::infinite: {
            const auto r = bits_() % 6;
            return r == 0 ? INFINITY : r == 1 ? -INFINITY : std::uniform_real_distribution<float>(-1e30f, 1e30f)(bits_);
        }
        case Family::cancelling: {
            const float mantissa = bits_() % 2 ? 1.0f : 1.5f;
            const float value = std::ldexp(mantissa, 30 * (static_cast<int>(bits_() % 3) - 1));
            return bits_() % 2 ? value : -value;
        }
        case Family::boundary: return boundary_[bits_() % boundary_.size()];
        }
        return 0.0f;
    }
    void fill(std::span<float> values, Family family)
    {
        for (auto &v : values)
            v = draw(family);
    }
};
struct Tally
{
    std::uint64_t cases{}, nan_cases{}, nan_payload_differences{};
    // Compares two equally sized byte images as 32-bit words. Words listed in
    // float_words must match bit for bit unless both are NaN (counted apart);
    // every other word (masks, untouched sentinels) must match exactly.
    void compare(std::span<const std::uint8_t> expected, std::span<const std::uint8_t> actual,
                 std::initializer_list<unsigned> float_words, const char *what)
    {
        compare_words(expected, actual, [&](unsigned k) {
            for (const auto w : float_words)
                if (w == k)
                    return true;
            return false;
        }, what);
    }
    // Same, with every word NaN-aware (images where any word may hold a float).
    template <class T> void compare_all_float(const T &expected, const T &actual, const char *what)
    {
        compare_words(std::span(reinterpret_cast<const std::uint8_t *>(&expected), sizeof expected),
                      std::span(reinterpret_cast<const std::uint8_t *>(&actual), sizeof actual),
                      [](unsigned) { return true; }, what);
    }
    template <class IsFloat>
    void compare_words(std::span<const std::uint8_t> expected, std::span<const std::uint8_t> actual, IsFloat is_float_word,
                       const char *what)
    {
        if (expected.size() != actual.size() || expected.size() % 4)
            throw std::logic_error("compare: image sizes");
        bool nan = false;
        for (unsigned k = 0; k < expected.size() / 4; ++k)
        {
            std::uint32_t e, a;
            std::memcpy(&e, expected.data() + 4 * k, 4);
            std::memcpy(&a, actual.data() + 4 * k, 4);
            if (is_float_word(k) && std::isnan(std::bit_cast<float>(e)) && std::isnan(std::bit_cast<float>(a)))
            {
                nan = true;
                nan_payload_differences += e != a;
                continue;
            }
            if (e != a)
            {
                std::cerr << what << " word " << k << ": expected 0x" << std::hex << e << " got 0x" << a << std::dec
                          << " (case " << cases << ")\n";
                throw std::runtime_error("bit mismatch");
            }
        }
        nan_cases += nan;
        ++cases;
    }
    // Same, for two objects of one trivially copyable type (e.g. std::array images).
    template <class T>
    void compare(const T &expected, const T &actual, std::initializer_list<unsigned> float_words, const char *what)
    {
        compare(std::span(reinterpret_cast<const std::uint8_t *>(&expected), sizeof expected),
                std::span(reinterpret_cast<const std::uint8_t *>(&actual), sizeof actual), float_words, what);
    }
    void report(bool native) const
    {
        std::cout << "{\"passed\":true,\"comparisons\":" << cases << ",\"nan_comparisons\":" << nan_cases
                  << ",\"nan_payload_differences\":" << nan_payload_differences
                  << ",\"native_asm_compared\":" << (native ? "true" : "false") << "}\n";
    }
};
template <class T> std::uint64_t address(T *p) noexcept
{
    return reinterpret_cast<std::uint64_t>(p);
}
} // namespace sgn::test::x87
