#pragma once
#include "sgn/platform/win32_handles.hpp"

// NEW, porting macOS/Linux (Fase 4.6): the few Win32 calls the host keeps on the game path, under
// their own names so that the source files stay as they are. src/platform/win32_host.cpp. Never
// included on Windows.
#if defined(_WIN32)
#error win32_host.hpp replaces windows.h outside Windows only
#endif
std::uint32_t GetTickCount() noexcept; // milliseconds, wrapping at 2^32
void Sleep(std::uint32_t milliseconds) noexcept;
int ShowCursor(int show) noexcept;
void OutputDebugStringA(const char *text) noexcept; // standard error
