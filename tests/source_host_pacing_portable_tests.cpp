#include "sgn/host_graphics_settings.hpp"
#include "sgn/host_presentation_presenter.hpp"
#include "sgn/platform/clock.hpp"
#include "sgn/renderer.hpp"
#include "sgn/source_host_pacing.hpp"
#include <deque>
#include <iostream>
#include <string>

// NEW (porting macOS/Linux, Fase 4.6): the pacing rules without a window. 44EA60 hears "queue empty"
// only for a due tick in scenes 1 and 2, on a 60 Hz host deadline elsewhere; messages go first; while
// the window words stop passes it still hears "empty", after a bounded wait. The source's tick
// predicate keeps its cases.
// The test has no renderer and no presenter: only their link names.
struct sgn::Renderer::Impl
{
};
sgn::Renderer::~Renderer() = default;
namespace
{
bool presenter_active{};
int presents{};
std::uint64_t present_ns{};
} // namespace
namespace sgn::host_presentation
{
// The pacing only asks these; the presenter's own work is not under test here.
void InterpolatingPresenter::observe_completed_frames()
{
}
bool InterpolatingPresenter::active() const noexcept
{
    return presenter_active;
}
bool InterpolatingPresenter::wants_present() const noexcept
{
    return presenter_active;
}
bool InterpolatingPresenter::present(PresentGate *)
{
    ++presents;
    sgn::platform::sleep_until_ns(sgn::platform::monotonic_ns() + present_ns);
    return true;
}
struct InterpolatingPresenter::Impl
{
};
InterpolatingPresenter::~InterpolatingPresenter() = default;
} // namespace sgn::host_presentation
namespace
{
using namespace sgn;
using namespace sgn::retail;
int failures = 0;
void require(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
struct Messages final : SourceApplicationMessages
{
    std::deque<std::uint32_t> queue;
    std::uint32_t current{};
    int translated{}, dispatched{};
    bool peek_removed() override
    {
        if (queue.empty())
            return false;
        current = queue.front();
        queue.pop_front();
        return true;
    }
    std::uint32_t message_id() const override
    {
        return current;
    }
    std::uint32_t source_wparam() const override
    {
        return current + 1;
    }
    void translate() override
    {
        ++translated;
    }
    void dispatch() override
    {
        ++dispatched;
    }
};
// 6000 units per second, on the real clock.
struct Counter final : FrontendPerformanceCounter
{
    std::uint64_t base{platform::monotonic_ns()};
    std::uint64_t counter() override
    {
        return (platform::monotonic_ns() - base) * 6000u / platform::monotonic_frequency;
    }
    std::uint64_t frequency() override
    {
        return 6000;
    }
};
struct Fixture
{
    explicit Fixture(host_presentation::InterpolatingPresenter *presenter = nullptr)
        : paced{messages, SourceHostPacingWorld{scene, clock, fixed_a, fixed_b, active, mode}, counter, no_renderer,
                presenter}
    {
    }
    Messages messages;
    Counter counter;
    RetailTickClock clock{};
    std::uint32_t scene{1}, fixed_a{}, fixed_b{}, active{1}, mode{};
    std::unique_ptr<Renderer> no_renderer;
    SourceHostPacedMessages paced;
};
double elapsed_ms(std::uint64_t from)
{
    return double(platform::monotonic_ns() - from) / 1e6;
}
// Interpolated presents between two ticks 100 ms apart.
int presents_in_a_tick(std::uint32_t limit, bool vsync, std::uint64_t cost_ns, bool scene_gated = true,
                       std::uint32_t window_active = 1)
{
    auto settings = host_graphics::current();
    settings.frame_rate_limit = limit;
    settings.vsync = vsync;
    host_graphics::set(settings);
    alignas(host_presentation::InterpolatingPresenter) static std::byte storage[sizeof(host_presentation::InterpolatingPresenter)]{};
    Fixture f(reinterpret_cast<host_presentation::InterpolatingPresenter *>(storage));
    f.scene = scene_gated ? 1 : 3;
    f.active = window_active;
    f.clock.increment = 100;
    f.clock.scheduled = static_cast<std::uint32_t>(f.counter.counter()) + 600; // 100 ms
    presenter_active = true;
    presents = 0;
    present_ns = cost_ns;
    const auto from = platform::monotonic_ns();
    require(!f.paced.peek_removed(), "the pass is released");
    const auto waited = elapsed_ms(from);
    if (scene_gated && window_active)
        require(waited >= 99.0 && waited < 125.0, "the pass runs at its tick: " + std::to_string(waited) + " ms");
    presenter_active = false;
    return presents;
}
} // namespace

int main()
{
    // Between ticks: interpolated frames, up to the limit, and never past the tick.
    {
        auto count = presents_in_a_tick(100, false, 100'000);
        require(count >= 4 && count <= 11, "100 fps limit: " + std::to_string(count));
        count = presents_in_a_tick(360, false, 100'000);
        require(count >= 12 && count <= 37, "360 fps limit: " + std::to_string(count));
        count = presents_in_a_tick(0, false, 100'000);
        require(count >= 8 && count <= 25, "no limit, no vsync: the implicit cap: " + std::to_string(count));
        count = presents_in_a_tick(0, true, 8'000'000);
        require(count >= 4 && count <= 13, "vsync: the present itself paces: " + std::to_string(count));
        count = presents_in_a_tick(0, true, 40'000'000);
        require(count >= 1 && count <= 2, "slow presents are not started past the tick: " + std::to_string(count));
        require(presents_in_a_tick(100, false, 100'000, false) == 0, "not outside the source clock's scenes");
        require(presents_in_a_tick(100, false, 100'000, true, 0) == 0, "not while the window stops passes");
        // A present slower than the gap between ticks still shows one frame per pass: the race shows
        // nothing else while the presenter is active. Also when the tick is already due.
        auto settings = host_graphics::current();
        settings.frame_rate_limit = 0;
        settings.vsync = true;
        host_graphics::set(settings);
        alignas(host_presentation::InterpolatingPresenter) static std::byte
            storage[sizeof(host_presentation::InterpolatingPresenter)]{};
        Fixture f(reinterpret_cast<host_presentation::InterpolatingPresenter *>(storage));
        f.clock.increment = 100;
        presenter_active = true;
        present_ns = 30'000'000;
        for (const auto ahead : {60, 60, 0, 0})
        {
            f.clock.scheduled = static_cast<std::uint32_t>(f.counter.counter()) + ahead; // 10 ms, or due
            presents = 0;
            require(!f.paced.peek_removed(), "the pass is released");
            require(presents == 1, "one slow present per pass: " + std::to_string(presents));
        }
        presenter_active = false;
    }
    // The predicate: 0 means a tick is due.
    {
        RetailTickClock c{};
        c.increment = 100;
        c.scheduled = 1000;
        require(source_host_counts_until_tick(c, 1001) == 0, "past the schedule: due");
        require(source_host_counts_until_tick(c, 1000) == 1, "at the schedule: the JNC test needs one more");
        require(source_host_counts_until_tick(c, 900) == 101, "before it");
        require(source_host_counts_until_tick(c, 1000 + 3000 + 1) == 0, "beyond 30 increments: resync, due");
        c.scheduled = 5000;
        require(source_host_counts_until_tick(c, 1999) == 0, "far before it: resync, due");
        require(source_host_counts_until_tick(c, 2000) == 3001, "at the threshold before it");
    }
    // Messages come first and carry their fields.
    {
        Fixture f;
        f.clock.increment = 100;
        f.clock.scheduled = 0;
        f.messages.queue = {5, 6};
        require(f.paced.peek_removed() && f.paced.message_id() == 5 && f.paced.source_wparam() == 6, "a message");
        f.paced.translate();
        f.paced.dispatch();
        require(f.messages.translated == 1 && f.messages.dispatched == 1, "forwarded");
        require(f.paced.peek_removed() && f.paced.message_id() == 6, "the next one");
    }
    // Scenes 1 and 2: "empty" only once the tick is due.
    for (const std::uint32_t scene : {1u, 2u})
    {
        Fixture f;
        f.scene = scene;
        f.clock.increment = 100;
        f.clock.scheduled = static_cast<std::uint32_t>(f.counter.counter()) + 120; // 20 ms from now
        const auto from = platform::monotonic_ns();
        require(!f.paced.peek_removed(), "released");
        const auto waited = elapsed_ms(from);
        require(waited >= 19.0 && waited < 60.0, "waited for the tick: " + std::to_string(waited) + " ms");
        require(f.counter.counter() > f.clock.scheduled, "the tick is due");
    }
    // A due tick: at once.
    {
        Fixture f;
        f.clock.increment = 100;
        f.clock.scheduled = 0;
        (void)f.counter;
        while (f.counter.counter() < 2)
            ;
        const auto from = platform::monotonic_ns();
        require(!f.paced.peek_removed(), "released");
        require(elapsed_ms(from) < 5.0, "no wait");
    }
    // Fixed mode and other scenes: a 60 Hz host deadline, from the first pass.
    for (const auto setup : {0, 1, 2})
    {
        Fixture f;
        f.clock.increment = 100;
        f.scene = setup == 0 ? 3 : 1;
        f.fixed_a = setup == 1;
        f.fixed_b = setup == 2;
        const auto from = platform::monotonic_ns();
        for (int pass = 0; pass < 7; ++pass)
            require(!f.paced.peek_removed(), "pass");
        const auto waited = elapsed_ms(from);
        require(waited >= 95.0 && waited < 160.0, "six periods of 1/60 s: " + std::to_string(waited) + " ms");
    }
    // The increment defaults to frequency / 60 before the clock has one.
    {
        Fixture f;
        f.scene = 0;
        const auto from = platform::monotonic_ns();
        for (int pass = 0; pass < 4; ++pass)
            (void)f.paced.peek_removed();
        const auto waited = elapsed_ms(from);
        require(waited >= 45.0 && waited < 90.0, "default cadence: " + std::to_string(waited) + " ms");
    }
    // Window words stop passes: a bounded wait, then "empty" so 44E9D0 still runs.
    for (const auto setup : {0, 1})
    {
        Fixture f;
        f.clock.increment = 100;
        f.scene = 3;
        f.active = setup == 0 ? 0 : 1;
        f.mode = setup == 1 ? 1 : 0;
        const auto from = platform::monotonic_ns();
        require(!f.paced.peek_removed(), "empty while inactive");
        const auto waited = elapsed_ms(from);
        require(waited >= 9.0 && waited < 40.0, "bounded wait: " + std::to_string(waited) + " ms");
    }
    // The loading counter returns only once a tick is due; fixed mode reads straight through.
    {
        Counter inner;
        RetailTickClock c{};
        c.increment = 100;
        c.scheduled = static_cast<std::uint32_t>(inner.counter()) + 60; // 10 ms
        std::uint32_t a{}, b{};
        SourceHostLoadingPacedCounter loading(inner, c, a, b);
        require(loading.frequency() == 6000, "inner frequency");
        const auto from = platform::monotonic_ns();
        const auto value = loading.counter();
        require(value > c.scheduled && elapsed_ms(from) >= 9.0, "waits for the tick");
        c.scheduled = static_cast<std::uint32_t>(inner.counter()) + 2000; // inside the resync window
        a = 1;
        const auto quick = platform::monotonic_ns();
        (void)loading.counter();
        require(elapsed_ms(quick) < 5.0, "fixed mode does not wait");
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
