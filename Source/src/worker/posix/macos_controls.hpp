#pragma once

#include <cerrno>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

namespace vove::worker {

// The dedicated group leader monitors parent death and RSS outside the renderer.
inline bool macos_worker_controls() noexcept {
    rlimit files{}, cpu{}, output{};
    const auto parent = ::getppid();
    if (parent <= 1 || ::getpgrp() != parent ||
        ::getrlimit(RLIMIT_NOFILE, &files) != 0 || files.rlim_cur > 64 ||
        ::getrlimit(RLIMIT_CPU, &cpu) != 0 || cpu.rlim_cur == RLIM_INFINITY ||
        ::getrlimit(RLIMIT_FSIZE, &output) != 0 || output.rlim_cur == RLIM_INFINITY) {
        return false;
    }
    // dyld needs the root directory itself, but the users directory is out of scope.
    const int users = ::open("/Users", O_RDONLY | O_DIRECTORY);
    if (users >= 0) {
        ::close(users);
        return false;
    }
    return errno == EPERM || errno == EACCES;
}

} // namespace vove::worker
