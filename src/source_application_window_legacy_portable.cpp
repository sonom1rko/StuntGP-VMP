#include "sgn/assets.hpp"
#include "sgn/menu_keyboard_acquisition.hpp"
#include "sgn/platform/sdl3_input.hpp"
#include "sgn/source_application_window_initialize.hpp"
#include "sgn/source_application_window_start_win32.hpp"

// NEW, porting macOS/Linux (Fase 4.6): the two functions of the 44E890 window path the host links.
// The new host adopts its window through NewHostD3D12WindowStartup: 44E890 itself stays unreached
// there, as on Windows, and refuses here. 44E870 runs: ten reads of the keyboard state.
namespace sgn::retail
{
void acquire_source_keyboard_44e870(RaceInitializationState &startup)
{
    auto bytes = menu_keyboard_bytes(startup);
    platform::SdlMenuKeyboardAcquisition keyboard;
    for (unsigned remaining = 10; remaining != 0; --remaining)
        keyboard.acquire_45ec00(bytes);
}
std::uint32_t initialize_source_window_44e890(const SourceApplicationEntryArguments &, SourceWindowStartupWords,
                                              SourceWindowStartupLiterals, WNDPROC, SourceDrawStartupFailure &,
                                              SourceApplicationSurfaceRegistry, SourceWindowSurfaceStartup &,
                                              RaceInitializationState &, std::span<const std::uint8_t, 1024>,
                                              std::span<PALETTEENTRY, 256>)
{
    throw FormatError("44E890 and DirectDraw are not on this host");
}
} // namespace sgn::retail
