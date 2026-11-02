#include "sgn/detail/core_math.hpp"
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

// NEW (porting macOS/Linux, Fase 2): the vendored CORE-MATH functions (third_party/core-math).
// 1. exact cases the color tables rely on (pow(i, 2) for integers, simple roots, sin/cos of 0);
// 2. agreement with the host libm within one ulp (integration sanity, libm is not exact);
// 3. cross-platform identity: inputs come from a fixed integer sequence (no std distributions,
//    whose results differ between standard libraries), and the hash of every result bit pattern
//    must equal the value recorded below on every platform: correct rounding leaves no choice.
namespace {
void require(bool ok, const char *what) { if (!ok) throw std::runtime_error(what); }
std::uint64_t state = 0x5eed5eed5eed5eedull;
std::uint64_t next() { // splitmix64
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
double in_range(double low, double high) { return low + (high - low) * double(next() >> 11) * 0x1p-53; }
std::uint64_t ulps(double a, double b) {
    const auto ia = std::bit_cast<std::int64_t>(a), ib = std::bit_cast<std::int64_t>(b);
    return ia > ib ? std::uint64_t(ia - ib) : std::uint64_t(ib - ia);
}
}
int main() try {
    for (int i = 0; i <= 256; ++i)
        require(cr_pow(double(i), 2.0) == double(i) * i, "pow(i, 2) exact");
    require(cr_pow(256.0, 0.5) == 16.0 && cr_pow(2.0, 10.0) == 1024.0 && cr_pow(10.0, -1.0) == 0.1, "pow exact cases");
    require(std::bit_cast<std::uint64_t>(cr_sin(-0.0)) == std::bit_cast<std::uint64_t>(-0.0) && cr_cos(0.0) == 1.0, "sin/cos at zero");
    std::uint64_t hash = 0xcbf29ce484222325ull, far = 0;
    const auto mix = [&](double v) { hash = (hash ^ std::bit_cast<std::uint64_t>(v)) * 0x100000001b3ull; };
    for (int n = 0; n < 100000; ++n) {
        const double base = in_range(0.0, 256.0), exponent = in_range(-4.0, 4.0), angle = in_range(-1e3, 1e3);
        const double p = cr_pow(base, exponent), s = cr_sin(angle), c = cr_cos(angle);
        far += ulps(p, std::pow(base, exponent)) > 1 || ulps(s, std::sin(angle)) > 1 || ulps(c, std::cos(angle)) > 1;
        mix(p); mix(s); mix(c);
    }
    require(far == 0, "a CORE-MATH result is more than one ulp from the host libm");
    // Recorded on 2 November 2026; identical with Apple Clang 21 (macOS arm64), GCC 14 (Linux aarch64 and
    // x86-64) and Clang 18 (Linux aarch64).
    constexpr std::uint64_t expected = 0xd7a2baa066d7236bull;
    require(hash == expected, "results differ from the recorded cross-platform hash");
    std::cout << "{\"passed\":true,\"hash\":\"0x" << std::hex << hash << "\"}\n";
    return 0;
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
