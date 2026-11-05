#include "sgn/detail/pass_parallel.hpp"
#include <atomic>
#include <cfenv>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

// NEW (porting macOS/Linux): pass_parallel_for gives pool workers the caller's
// floating-point control and merges the exception flags they raise back into the
// caller, on x86 through MXCSR and elsewhere through <cfenv> (AArch64 FPCR/FPSR).
// A non-default rounding mode makes the control transfer observable; only bands
// run by a pool worker divide by zero, so the caller's flag can come only from
// the merge. Bands are claimed dynamically, so the run repeats until a worker ran one.
namespace {
void require(bool ok, const char *what) { if (!ok) throw std::runtime_error(what); }
volatile double one = 1.0, three = 3.0, zero = 0.0;
}
int main() try {
    using namespace sgn::retail::detail;
    if (sgn::host_parallel::concurrency() < 2) {
        std::cout << "{\"passed\":true,\"skipped\":\"single-threaded host: pass_parallel_for runs inline\"}\n";
        return 0;
    }
    constexpr std::uint32_t count = 64 * 1024;
    std::vector<double> results(count);
    const auto caller = std::this_thread::get_id();
    for (unsigned attempt = 1; attempt <= 100; ++attempt) {
        std::atomic<unsigned> worker_bands{0};
        require(std::fesetround(FE_UPWARD) == 0, "set caller rounding");
        std::feclearexcept(FE_ALL_EXCEPT);
        pass_parallel_for(count, [&](std::uint32_t first, std::uint32_t last) noexcept {
            const bool worker = std::this_thread::get_id() != caller;
            worker_bands.fetch_add(worker, std::memory_order_relaxed);
            for (auto i = first; i < last; ++i)
                results[i] = worker && i == first ? one / zero : one / three;
        });
        const bool flag = std::fetestexcept(FE_DIVBYZERO) != 0;
        const int rounding = std::fegetround();
        std::fesetround(FE_TONEAREST);
        if (worker_bands.load() == 0) {
            require(!flag, "divide-by-zero flag without any worker band");
            continue;
        }
        const double upward = std::nextafter(one / three, 2.0); // 1/3 rounds down to nearest
        unsigned wrong = 0, infinities = 0;
        for (const auto r : results) {
            infinities += std::isinf(r);
            wrong += !std::isinf(r) && r != upward;
        }
        require(wrong == 0, "a band did not run under the caller's rounding control");
        require(infinities == worker_bands.load(), "one division by zero per worker band");
        require(flag, "a worker's divide-by-zero flag did not reach the caller");
        require(rounding == FE_UPWARD, "the caller's rounding control changed");
        std::cout << "{\"passed\":true,\"attempts\":" << attempt << ",\"worker_bands\":" << worker_bands.load()
                  << ",\"threads\":" << sgn::host_parallel::concurrency() << "}\n";
        return 0;
    }
    throw std::runtime_error("no band ran on a pool worker in 100 attempts");
} catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
