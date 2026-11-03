#include "sgn/source_music_timer_dispatch.hpp"
#include "sgn/platform/clock.hpp"
#include "sgn/platform/owner_queue.hpp"
#include "sgn/race_session_platform.hpp"
#include "sgn/source_music_periodic.hpp"
#include <atomic>
#include <exception>
#include <limits>
#include <map>
#include <stdexcept>
#include <thread>

// NEW PORT (porting macOS/Linux, Fase 3.3c): src/source_music_timer_dispatch.cpp without WinMM.
// Same structure and rules: timeSetEvent(TIME_PERIODIC | TIME_KILL_SYNCHRONOUS) becomes
// sgn::platform::PeriodicTimer (a drift-free periodic thread whose stop() joins, so a killed
// timer never calls back); its callback, like timer_proc, touches no game state and only posts
// the timer token to the owner thread (OwnerQueue instead of PostMessage to a message-only
// window); the owner thread runs the source callback when it pumps (pump_owner_messages, where
// Windows pumps messages). Stale or cancelled tokens are ignored; a failing callback is
// recorded and its timer killed; check_health rethrows it or reports a failed post.
// The resolution argument is accepted and unused, as WinMM may ignore it.
namespace sgn::retail
{
struct SourceMusicTimerDispatch::Impl : std::enable_shared_from_this<Impl>
{
    struct Timer
    {
        std::uintptr_t token{};
        std::uint32_t native_id{};
        std::atomic<bool> post_failed{false};
        std::function<void(std::shared_ptr<RaceSessionPlatform>)> callback;
        platform::PeriodicTimer periodic;
    };
    std::weak_ptr<RaceSessionPlatform> owner;
    std::thread::id thread = std::this_thread::get_id();
    std::shared_ptr<platform::OwnerQueue> queue = platform::OwnerQueue::current();
    std::uintptr_t next = 1;
    std::uint32_t next_native = 1;
    std::map<std::uintptr_t, std::unique_ptr<Timer>> timers;
    std::exception_ptr failure;
    bool closed = false;
    explicit Impl(const std::shared_ptr<RaceSessionPlatform> &p) : owner(p) {}
    void require_thread() const
    {
        if (std::this_thread::get_id() != thread)
            throw std::logic_error("music timer foreign thread");
    }
    // Owner thread, from the queue: the counterpart of the window procedure's tick_message.
    void tick(std::uintptr_t token)
    {
        if (closed)
            return;
        const auto found = timers.find(token);
        if (found == timers.end())
            return; // cancelled/stale message
        const auto id = found->second->native_id;
        try
        {
            auto retained = owner.lock();
            if (!retained)
            {
                (void)kill(id);
                return;
            }
            retained->require_owner_thread();
            const auto callback = found->second->callback;
            callback(std::move(retained));
        }
        catch (...)
        {
            if (!failure)
                failure = std::current_exception();
            (void)kill(id);
        }
    }
    std::uint32_t kill(std::uint32_t id)
    {
        require_thread();
        for (auto it = timers.begin(); it != timers.end(); ++it)
            if (it->second->native_id == id)
            {
                it->second->periodic.stop(); // synchronous: no callback after this returns
                timers.erase(it);
                return 0; // TIMERR_NOERROR
            }
        return 97; // TIMERR_NOCANDO
    }
    void close() noexcept
    {
        if (std::this_thread::get_id() != thread)
            std::terminate();
        closed = true;
        for (auto &[token, timer] : timers)
        {
            (void)token;
            timer->periodic.stop();
        }
        timers.clear();
    }
};
SourceMusicTimerDispatch::SourceMusicTimerDispatch(std::shared_ptr<RaceSessionPlatform> owner)
{
    if (!owner)
        throw std::invalid_argument("music timer needs owner");
    owner->require_owner_thread();
    impl_ = std::make_shared<Impl>(owner);
}
SourceMusicTimerDispatch::~SourceMusicTimerDispatch()
{
    impl_->close();
}
std::uint32_t SourceMusicTimerDispatch::start(std::uint32_t delay, std::uint32_t resolution,
                                              std::function<void(std::shared_ptr<RaceSessionPlatform>)> callback,
                                              std::uint32_t flags)
{
    impl_->require_thread();
    (void)resolution;
    if (impl_->closed || !callback || flags != 1)
        throw std::invalid_argument("music timer source arguments");
    const auto owner = impl_->owner.lock();
    if (!owner)
        throw std::logic_error("music timer owner expired");
    if (impl_->next == std::numeric_limits<std::uintptr_t>::max())
        throw std::overflow_error("music timer tokens exhausted");
    if (delay == 0 || impl_->next_native == 0)
        return 0; // timeSetEvent rejects a zero delay
    const auto token = impl_->next++;
    auto timer = std::make_unique<Impl::Timer>();
    timer->token = token;
    timer->callback = std::move(callback);
    auto [slot, inserted] = impl_->timers.emplace(token, std::move(timer));
    if (!inserted)
        throw std::logic_error("duplicate timer token");
    auto *raw = slot->second.get();
    const std::weak_ptr<Impl> weak = impl_;
    const auto queue = impl_->queue;
    try
    {
        raw->periodic.start(delay, [raw, weak, queue, token] {
            // No game state, mutex or owner destruction on the timer thread.
            if (!queue->post([weak, token] {
                    if (const auto self = weak.lock())
                        self->tick(token);
                }))
                raw->post_failed.store(true, std::memory_order_relaxed);
        });
    }
    catch (...)
    {
        impl_->timers.erase(slot);
        return 0;
    }
    raw->native_id = impl_->next_native++;
    return raw->native_id;
}
std::uint32_t SourceMusicTimerDispatch::kill(std::uint32_t id)
{
    return impl_->kill(id);
}
std::uint32_t SourceMusicTimerDispatch::start_source(std::uint32_t delay, std::uint32_t resolution,
                                                     std::weak_ptr<RaceSessionPlatform> expected,
                                                     std::weak_ptr<SourceMusicPeriodicIO> device,
                                                     std::weak_ptr<SourceMusicWaveIO> wave, std::uint32_t site,
                                                     std::uint32_t flags)
{
    impl_->require_thread();
    const auto actual = impl_->owner.lock();
    const auto supplied = expected.lock();
    if (!actual || actual != supplied || site != 0x00460510u || device.expired() || wave.expired())
        throw std::invalid_argument("music callback owner or source identity differs");
    return start(
        delay, resolution,
        [device, wave](std::shared_ptr<RaceSessionPlatform> owner) {
            const auto retained_device = device.lock();
            const auto retained_wave = wave.lock();
            if (!retained_device || !retained_wave)
                throw std::logic_error("music callback I/O lifetime expired");
            source_music_periodic_460510(std::move(owner), *retained_device, *retained_wave);
        },
        flags);
}
void SourceMusicTimerDispatch::check_health()
{
    impl_->require_thread();
    if (impl_->failure)
        std::rethrow_exception(impl_->failure);
    for (const auto &[token, timer] : impl_->timers)
    {
        (void)token;
        if (timer->post_failed.load(std::memory_order_relaxed))
            throw std::runtime_error("music timer owner message delivery failed");
    }
}
} // namespace sgn::retail
