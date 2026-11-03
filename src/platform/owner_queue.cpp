#include "sgn/platform/owner_queue.hpp"
#include <deque>
#include <iterator>
#include <mutex>
#include <new>

// NEW, porting macOS/Linux (Fase 3.3c): see include/sgn/platform/owner_queue.hpp.
namespace sgn::platform
{
struct OwnerQueue::State
{
    std::mutex mutex;
    std::deque<std::function<void()>> work;
    bool closed{};
};
OwnerQueue::OwnerQueue(std::unique_ptr<State> state) : state_(std::move(state)) {}
OwnerQueue::~OwnerQueue() = default;
std::shared_ptr<OwnerQueue> OwnerQueue::current()
{
    struct Holder
    {
        std::shared_ptr<OwnerQueue> queue;
        ~Holder()
        {
            if (queue)
                queue->close();
        }
    };
    thread_local Holder holder;
    if (!holder.queue)
        holder.queue = std::shared_ptr<OwnerQueue>(new OwnerQueue(std::make_unique<State>()));
    return holder.queue;
}
bool OwnerQueue::post(std::function<void()> work) noexcept
{
    try
    {
        std::lock_guard lock(state_->mutex);
        if (state_->closed || !work)
            return false;
        state_->work.push_back(std::move(work));
        return true;
    }
    catch (...)
    {
        return false; // allocation failure: the message is not posted
    }
}
std::size_t OwnerQueue::pump()
{
    std::deque<std::function<void()>> batch;
    {
        std::lock_guard lock(state_->mutex);
        batch.swap(state_->work);
    }
    std::size_t ran = 0;
    while (!batch.empty())
    {
        auto work = std::move(batch.front());
        batch.pop_front();
        ++ran;
        try
        {
            work();
        }
        catch (...)
        {
            // The unrun rest stays queued, ahead of later posts; the exception reaches the pump caller.
            std::lock_guard lock(state_->mutex);
            if (!state_->closed)
                state_->work.insert(state_->work.begin(), std::make_move_iterator(batch.begin()),
                                    std::make_move_iterator(batch.end()));
            throw;
        }
    }
    return ran;
}
void OwnerQueue::close() noexcept
{
    std::lock_guard lock(state_->mutex);
    state_->closed = true;
    state_->work.clear();
}
std::size_t pump_owner_messages()
{
    return OwnerQueue::current()->pump();
}
} // namespace sgn::platform
