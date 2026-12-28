#pragma once

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

namespace vove::fileops::posix {

// Publication and journal recovery require a single exclusive filesystem operation.
inline int rename_exclusive(int from, const char *name, int to, const char *target) noexcept {
#if defined(__APPLE__)
    return ::renameatx_np(from, name, to, target, RENAME_EXCL);
#elif defined(__linux__) && defined(SYS_renameat2)
    return static_cast<int>(::syscall(SYS_renameat2, from, name, to, target, 1U));
#else
    (void)from;
    (void)name;
    (void)to;
    (void)target;
    errno = ENOSYS;
    return -1;
#endif
}

} // namespace vove::fileops::posix
