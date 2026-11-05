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
using DWORD = std::uint32_t;
using ATOM = std::uint16_t;
using WNDPROC = std::intptr_t (*)(HWND, std::uint32_t, std::uintptr_t, std::intptr_t);
struct PALETTEENTRY
{
    std::uint8_t peRed, peGreen, peBlue, peFlags;
};
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#ifndef FAILED
#define FAILED(hr) (static_cast<std::int32_t>(hr) < 0)
#define SUCCEEDED(hr) (static_cast<std::int32_t>(hr) >= 0)
#endif
