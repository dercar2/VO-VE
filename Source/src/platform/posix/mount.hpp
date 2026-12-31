#pragma once

#include <cstdint>
#include <string_view>
#ifdef __APPLE__
#include <optional>
#include <string>
#include <sys/param.h>
#include <sys/mount.h>
#else
#include <sys/vfs.h>
#endif

namespace vove::platform {

#ifdef __APPLE__
// An empty key denotes a known local mount. A failed or unrecognised
// remote mount must not authorize Trash operations as if it were local.
[[nodiscard]] std::optional<std::string> verified_storage_key(const struct statfs &fs);
#endif

[[nodiscard]] inline bool smb_mount(const struct statfs &fs) noexcept {
#ifdef __APPLE__
    return std::string_view(fs.f_fstypename) == "smbfs";
#else
    const auto magic = static_cast<std::uint32_t>(fs.f_type);
    return magic == 0xFF534D42U || magic == 0xFE534D42U;
#endif
}

[[nodiscard]] inline bool local_mount(const struct statfs &fs) noexcept {
#ifdef __APPLE__
    return (fs.f_flags & MNT_LOCAL) != 0 && !smb_mount(fs);
#else
    return !smb_mount(fs);
#endif
}

} // namespace vove::platform
