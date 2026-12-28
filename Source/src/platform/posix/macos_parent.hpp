#pragma once

#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <sys/event.h>
#include <thread>
#include <unistd.h>

namespace vove::platform {

// Helpers are separate short-lived executables. Follow the actual parent, not a
// periodically looked-up PID that could already belong to another application.
inline bool watch_parent(pid_t parent = ::getppid()) noexcept {
    if (parent <= 1 || ::getppid() != parent) return false;
    const int fd = ::kqueue();
    if (fd < 0) return false;
    struct kevent event{};
    EV_SET(&event, static_cast<uintptr_t>(parent), EVFILT_PROC, EV_ADD | EV_ONESHOT,
           NOTE_EXIT, 0, nullptr);
    if (::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 ||
        ::kevent(fd, &event, 1, nullptr, 0, nullptr) != 0 || ::getppid() != parent) {
        ::close(fd);
        return false;
    }
    try {
        std::thread([fd] {
            struct kevent exit_event{};
            while (::kevent(fd, nullptr, 0, &exit_event, 1, nullptr) < 0 && errno == EINTR) {}
            ::_exit(8);
        }).detach();
    } catch (...) {
        ::close(fd);
        return false;
    }
    return true;
}

} // namespace vove::platform
