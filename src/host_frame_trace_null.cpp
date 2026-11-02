#include "sgn/host_frame_trace.hpp"

// NEW HOST, porting macOS/Linux: frame trace for builds without the Windows
// runtime (no DXGI swap chain, no game path that creates a Session). The
// header documents every hook as a no-op until a Session exists; here no
// Session ever records, so every hook keeps that documented inactive
// behaviour. Diagnostics only: nothing here is read by the game.
namespace sgn::host_frame_trace
{
bool scope_wanted(unsigned) noexcept
{
    return false;
}
void span(const char *, std::chrono::steady_clock::time_point, std::chrono::steady_clock::time_point,
          unsigned) noexcept
{
}
void value(const char *, std::int64_t) noexcept
{
}
void pass_begin(std::int64_t, std::uint32_t, std::uint32_t, std::uint64_t, bool) noexcept
{
}
void pass_end(std::uint32_t) noexcept
{
}
void loading_frame() noexcept
{
}
bool active() noexcept
{
    return false;
}
void interp_sample(const host_presentation::PresenterOptions &, double, double, double, double,
                   const host_presentation::ViewSnapshot *, const host_presentation::ViewSnapshot &, std::uint32_t,
                   std::uint32_t, double) noexcept
{
}
std::int64_t present_begin() noexcept
{
    return 0;
}
void present_end(IDXGISwapChain *, std::int64_t, long, unsigned, bool) noexcept
{
}
Session::Session(const std::uint32_t &, const std::uint32_t &, const std::filesystem::path &) noexcept
{
}
Session::~Session() = default;
} // namespace sgn::host_frame_trace
