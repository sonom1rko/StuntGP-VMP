#pragma once
#include "sgn/platform/sdl3_window.hpp"
#include "sgn/source_application_entry.hpp"
#include <exception>
#include <optional>

// NEW, porting macOS/Linux (Fase 4.6): 44EA60's PeekMessageA/TranslateMessage/DispatchMessageA on
// the SDL window, in place of Win32SourceApplicationMessages. Translation has nothing to do: the
// loop's messages already carry their characters. A failure caught in a callback is rethrown here,
// as the Windows adapter does.
namespace sgn::platform
{
class SdlSourceApplicationMessages final : public retail::SourceApplicationMessages
{
  public:
    SdlSourceApplicationMessages(SdlWindowMessageLoop &, const std::exception_ptr &window_failure);
    bool peek_removed() override;
    std::uint32_t message_id() const override;
    std::uint32_t source_wparam() const override;
    void translate() override;
    void dispatch() override;

  private:
    SdlWindowMessageLoop &loop_;
    const std::exception_ptr &failure_;
    std::optional<retail::SourceWindowMessage> message_;
    void rethrow() const;
    const retail::SourceWindowMessage &require_message() const;
};
} // namespace sgn::platform
