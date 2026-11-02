#include "sgn/platform/win32_error.hpp"
#include <cerrno>

namespace sgn::platform
{
std::uint32_t win32_error_from_errno(int error) noexcept
{
    switch (error)
    {
    case ENOENT:
    case ENOTDIR:
        return win32_error_path_not_found;
    case EACCES:
    case EPERM:
        return win32_error_access_denied;
    case EEXIST:
        return win32_error_already_exists;
    case EMFILE:
    case ENFILE:
        return 4; // ERROR_TOO_MANY_OPEN_FILES
    case ENOMEM:
        return 8; // ERROR_NOT_ENOUGH_MEMORY
    case EROFS:
        return 19; // ERROR_WRITE_PROTECT
    case EINVAL:
        return 87; // ERROR_INVALID_PARAMETER
    case ENOSPC:
        return 112; // ERROR_DISK_FULL
    case EBUSY:
        return 170; // ERROR_BUSY
    case ENAMETOOLONG:
        return 206; // ERROR_FILENAME_EXCED_RANGE
    case ELOOP:
        return 1921; // ERROR_CANT_RESOLVE_FILENAME
    case EIO:
    default:
        return 1117; // ERROR_IO_DEVICE: no closer Win32 code for this host failure
    }
}
} // namespace sgn::platform
