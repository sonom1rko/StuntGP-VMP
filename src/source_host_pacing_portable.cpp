#include "sgn/host_graphics_settings.hpp"
#include "sgn/host_presentation_presenter.hpp"
#include "sgn/platform/clock.hpp"
#include "sgn/source_host_pacing.hpp"
#include <algorithm>
#include <stdexcept>
#include <thread>

// NEW, porting macOS/Linux (Fase 4.6): the R18 pacing of src/source_host_pacing_win32.cpp without its
// display feedback. 44EA60 hears "queue empty" under the same rules (a due tick of the unchanged
// 442490 arithmetic in scenes 1 and 2, a host 60 Hz deadline otherwise, a bounded wait while the
// window words stop passes), so ticks and game speed are the same; the backend's present paces the
// frames instead of a frame-latency object. Between ticks the presenter shows interpolated frames
// (R19), capped by the frame rate limit (R27), and a present that would run past the due tick is not
// started (R28b). What is not here: presents inside a pass (R31) and the R30 waiting refinements.
namespace sgn::retail
{
std::uint32_t source_host_counts_until_tick(const RetailTickClock &clock, std::uint32_t observed) noexcept
{
    // 4424AD..4424CF: EAX=observed-scheduled; CDQ/XOR/SUB magnitude (INT_MIN
    // stays 0x80000000); threshold=increment*30 with 32-bit wrap (LEA/LEA/SHL).
    const std::uint32_t delta = observed - clock.scheduled;
    const std::uint32_t sign = 0u - (delta >> 31);
    const std::uint32_t magnitude = (delta ^ sign) - sign;
    const std::uint32_t threshold = clock.increment * 30u;
    if (magnitude > threshold)
        return 0u; // 4424D4 JBE not taken: 4424D6/4424D7 store observed-1
    if (clock.scheduled < observed)
        return 0u; // 442834/441F1F CMP, JNC not taken
    // scheduled >= observed here and scheduled-observed <= threshold.
    return clock.scheduled - observed + 1u;
}
namespace
{
constexpr std::uint64_t idle_wait_ns = 10'000'000u; // messages are polled, so the idle wait stays short
// Without vsync and without a limit: the implicit cap of R28b, for a display whose refresh is not asked.
constexpr std::uint64_t uncapped_interval_ns = 1'000'000'000u / 240u;
void wait_counts(std::uint64_t counts, std::uint64_t frequency)
{
    platform::sleep_until_ns(platform::monotonic_ns() + counts * platform::monotonic_frequency / frequency);
}
} // namespace
struct SourceHostPacedMessages::Impl
{
    SourceApplicationMessages &native;
    SourceHostPacingWorld world;
    FrontendPerformanceCounter &counter;
    host_presentation::InterpolatingPresenter *presenter;
    std::thread::id owner{std::this_thread::get_id()};
    bool idle_waited{}, deadline_valid{};
    std::uint64_t deadline{};
    std::uint64_t next_present{}, present_cost{};
    bool presented_since_pass{};

    // One interpolated frame before the tick at `tick_at`, if it fits. True: time passed, look again.
    // The first one after a pass is not refused: the pass does not present while the presenter is
    // active, and a blocking present (vsync) would otherwise keep the estimate above every gap.
    bool present_before_tick(std::uint64_t tick_at)
    {
        if (!presenter || !pass_enabled() || !presenter->active() || !presenter->wants_present())
            return false;
        const auto settings = host_graphics::current();
        const std::uint64_t interval = settings.frame_rate_limit ? platform::monotonic_frequency / settings.frame_rate_limit
                                       : settings.vsync          ? 0u
                                                                 : uncapped_interval_ns;
        const auto now = platform::monotonic_ns();
        if (now < next_present)
        {
            if (now >= tick_at)
                return false;
            platform::sleep_until_ns(std::min(next_present, tick_at));
            return true;
        }
        if (presented_since_pass && now + present_cost >= tick_at)
            return false; // the pass runs on time and the present follows it
        if (!presenter->present())
            return false;
        presented_since_pass = true;
        // The estimate rises at once on a slow frame and decays slowly (R28b).
        const auto done = platform::monotonic_ns();
        present_cost = std::max(done - now, present_cost - present_cost / 16u);
        // Slots keep their phase while on time; a late present restarts it (R27).
        next_present = next_present + interval > now ? next_present + interval : now + interval;
        return true;
    }

    bool pass_enabled() const noexcept
    { // 44EB09..44EB19
        return world.window_word_61c374 != 0u && world.window_word_61c364 == 0u;
    }
    bool source_clock_gates() const noexcept
    { // 44EB1B..44EB34 and 4424A5/4424DE
        return (world.scene == 1u || world.scene == 2u) && world.fixed_mode_a != 1u && world.fixed_mode_b != 1u;
    }
    std::uint32_t source_frequency()
    {
        const auto frequency = static_cast<std::uint32_t>(counter.frequency());
        if (frequency == 0u)
            throw std::logic_error("Source counter frequency is zero");
        return frequency;
    }
    bool peek()
    {
        if (std::this_thread::get_id() != owner)
            throw std::logic_error("Paced application message queue used from another thread");
        for (;;)
        {
            if (native.peek_removed())
                return true;
            if (presenter)
                presenter->observe_completed_frames();
            if (!pass_enabled())
            {
                // 44EA60 would call only 44E9D0 here; report "empty" once per wait so it still runs.
                deadline_valid = false;
                if (!idle_waited)
                {
                    platform::sleep_until_ns(platform::monotonic_ns() + idle_wait_ns);
                    idle_waited = true;
                    continue;
                }
            }
            if (source_clock_gates())
            {
                deadline_valid = false;
                const auto observed = read_frontend_counter_434820(counter); // fresh host read, not stored
                const auto counts = source_host_counts_until_tick(world.clock, observed);
                const auto tick_at =
                    platform::monotonic_ns() + counts * platform::monotonic_frequency / source_frequency();
                if (present_before_tick(tick_at))
                    continue;
                if (counts)
                {
                    platform::sleep_until_ns(tick_at);
                    continue;
                }
            }
            else
            {
                const std::uint64_t now = counter.counter();
                const std::uint64_t increment = world.clock.increment ? world.clock.increment : source_frequency() / 60u;
                if (!deadline_valid || (now > deadline && now - deadline > increment * 30u))
                {
                    deadline = now; // same 30-increment resync rule as 442490
                    deadline_valid = true;
                }
                if (now < deadline)
                {
                    wait_counts(deadline - now, source_frequency());
                    continue;
                }
                deadline += increment;
            }
            idle_waited = false;
            presented_since_pass = false;
            return false; // 44EAEA JZ taken: 44E9D0 and the unchanged pass follow
        }
    }
};
SourceHostPacedMessages::SourceHostPacedMessages(SourceApplicationMessages &native, SourceHostPacingWorld world,
                                                 FrontendPerformanceCounter &counter, const std::unique_ptr<Renderer> &,
                                                 host_presentation::InterpolatingPresenter *presenter)
    : impl_(std::make_unique<Impl>(Impl{native, world, counter, presenter}))
{
}
SourceHostPacedMessages::~SourceHostPacedMessages() = default;
bool SourceHostPacedMessages::peek_removed()
{
    return impl_->peek();
}
std::uint32_t SourceHostPacedMessages::message_id() const
{
    return impl_->native.message_id();
}
std::uint32_t SourceHostPacedMessages::source_wparam() const
{
    return impl_->native.source_wparam();
}
void SourceHostPacedMessages::translate()
{
    impl_->native.translate();
}
void SourceHostPacedMessages::dispatch()
{
    impl_->native.dispatch();
}

SourceHostLoadingPacedCounter::SourceHostLoadingPacedCounter(FrontendPerformanceCounter &inner,
                                                             const RetailTickClock &clock,
                                                             const std::uint32_t &fixed_mode_a,
                                                             const std::uint32_t &fixed_mode_b)
    : inner_(inner), clock_(clock), fixed_mode_a_(fixed_mode_a), fixed_mode_b_(fixed_mode_b)
{
}
SourceHostLoadingPacedCounter::~SourceHostLoadingPacedCounter() = default;
std::uint64_t SourceHostLoadingPacedCounter::frequency()
{
    return inner_.frequency();
}
std::uint64_t SourceHostLoadingPacedCounter::counter()
{
    for (;;)
    {
        const auto value = inner_.counter();
        // Only 4424A8 reaches this read inside 445940; 4424DE never does.
        if (fixed_mode_a_ == 1u || fixed_mode_b_ == 1u)
            return value;
        const auto counts = source_host_counts_until_tick(clock_, static_cast<std::uint32_t>(value));
        if (counts == 0u)
            return value; // the caller's 442490 stores this same value
        const auto frequency = inner_.frequency();
        if (frequency == 0u)
            throw std::logic_error("Source counter frequency is zero");
        wait_counts(counts, frequency);
    }
}

// R30's thread and process scheduling has no portable form; the object only keeps its place.
struct SourceHostScheduling::Impl
{
};
SourceHostScheduling::SourceHostScheduling() noexcept = default;
SourceHostScheduling::~SourceHostScheduling() = default;
} // namespace sgn::retail
