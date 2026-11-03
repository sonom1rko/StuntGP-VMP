#pragma once
#include <cstddef>
#include <functional>
#include <memory>

// NEW, porting macOS/Linux (Fase 3.3c): the portable stand-in for a hidden message-only window
// and the message loop that dispatches it. On Windows a WinMM callback thread uses PostMessage
// to reach the game thread, and the game thread runs the posted work when it pumps messages.
// Here a thread posts work to another thread's queue, and that thread runs it in
// pump_owner_messages(), which the platform event loop calls where Windows pumps messages
// (Fase 3.5). Until then only tests pump.
namespace sgn::platform
{
class OwnerQueue final
{
  public:
    // The calling thread's queue, created on first use and closed when the thread exits.
    static std::shared_ptr<OwnerQueue> current();
    // Any thread. False if the queue is closed (PostMessage to a destroyed window).
    bool post(std::function<void()> work) noexcept;
    // Owner thread: runs the work posted before this call, in posting order. Work posted while
    // pumping waits for the next pump. Returns the number of items run.
    std::size_t pump();
    void close() noexcept;
    ~OwnerQueue();

  private:
    struct State;
    explicit OwnerQueue(std::unique_ptr<State>);
    std::unique_ptr<State> state_;
};
// OwnerQueue::current()->pump().
std::size_t pump_owner_messages();
} // namespace sgn::platform
