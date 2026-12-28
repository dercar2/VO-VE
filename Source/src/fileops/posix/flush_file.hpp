#pragma once

#include <cerrno>
#include <unistd.h>
#ifdef __APPLE__
#include <fcntl.h>
#include <string_view>
#include <sys/param.h>
#include <sys/mount.h>
#endif

namespace vove::fileops::posix {

// Regular files only. APFS journals and staged content need the same durability
// before retiring an original. Keep ordinary fsync for SMB and directory handles.
inline int flush_file(int fd) noexcept {
#ifdef __APPLE__
    struct statfs fs{};
    if (::fstatfs(fd, &fs) != 0) return -1;
    if ((fs.f_flags & MNT_LOCAL) != 0 && std::string_view(fs.f_fstypename) == "apfs")
        return ::fcntl(fd, F_FULLFSYNC);
#endif
    return ::fsync(fd);
}

} // namespace vove::fileops::posix
