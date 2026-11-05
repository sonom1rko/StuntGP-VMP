#include "sgn/platform/sdl3_source_messages.hpp"
#include <stdexcept>

// NEW, porting macOS/Linux (Fase 4.6): see include/sgn/platform/sdl3_source_messages.hpp.
namespace sgn::platform
{
SdlSourceApplicationMessages::SdlSourceApplicationMessages(SdlWindowMessageLoop &loop,
                                                           const std::exception_ptr &window_failure)
    : loop_(loop), failure_(window_failure)
{
}
void SdlSourceApplicationMessages::rethrow() const
{
    if (failure_)
        std::rethrow_exception(failure_);
}
const retail::SourceWindowMessage &SdlSourceApplicationMessages::require_message() const
{
    if (!message_)
        throw std::logic_error("Application message accessed without successful PeekMessage");
    return *message_;
}
bool SdlSourceApplicationMessages::peek_removed()
{
    rethrow();
    message_ = loop_.peek();
    rethrow();
    return message_.has_value();
}
std::uint32_t SdlSourceApplicationMessages::message_id() const
{
    return require_message().id;
}
std::uint32_t SdlSourceApplicationMessages::source_wparam() const
{
    return static_cast<std::uint32_t>(require_message().wparam);
}
void SdlSourceApplicationMessages::translate()
{
    (void)require_message();
}
void SdlSourceApplicationMessages::dispatch()
{
    const auto message = require_message();
    rethrow();
    loop_.dispatch(message);
    rethrow();
}
} // namespace sgn::platform
