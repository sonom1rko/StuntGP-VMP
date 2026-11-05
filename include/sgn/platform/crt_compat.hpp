#pragma once
#include <cstddef>
#include <cstdlib>
#include <cstring>

// NEW, porting macOS/Linux (Fase 4.6): the secure CRT functions of the host sources, outside
// Windows, with the behaviour they rely on. Never included on Windows.
#if defined(_WIN32)
#error crt_compat.hpp replaces the Microsoft CRT outside Windows only
#endif
// *size: the bytes the value needs with its NUL, 0 when the variable is not set. A value that does
// not fit leaves the buffer empty and returns nonzero, as ERANGE does.
inline int getenv_s(std::size_t *size, char *buffer, std::size_t capacity, const char *name) noexcept
{
    const char *value = std::getenv(name);
    *size = value ? std::strlen(value) + 1 : 0;
    if (capacity)
        buffer[0] = '\0';
    if (!value)
        return 0;
    if (*size > capacity)
        return 34;
    std::memcpy(buffer, value, *size);
    return 0;
}
