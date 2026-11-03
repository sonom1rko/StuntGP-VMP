#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 4.5): the Win32 handle names of the host headers, outside Windows.
// They stay opaque identities there: a window handle is the token of the SDL window
// (sdl3_window.hpp) and nothing dereferences any of them. Never included on Windows.
#if defined(_WIN32)
#error win32_handles.hpp replaces windows.h outside Windows only
#endif
using HRESULT = std::int32_t; // the same type as sgn::platform::dsound::HRESULT
using HANDLE = void *;
using HWND = struct HWND__ *;
using HINSTANCE = struct HINSTANCE__ *;
