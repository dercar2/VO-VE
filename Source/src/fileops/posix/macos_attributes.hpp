#pragma once

#include "vove/core/sha256.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <string_view>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace vove::fileops::posix {

struct AttributePrefix {
    const core::Sha256Digest &observed;
    bool matches{};
};

// Operate only on pinned descriptors. Include resource forks and Finder metadata in
// the proof used for recovery; never turn a failed attribute read into an empty set.
inline int attribute_proof(int source, core::Sha256Digest &digest, int target = -1,
                           AttributePrefix *prefix_check = nullptr) noexcept {
    try {
        constexpr std::size_t max_names = 64 * 1024;
        std::size_t remaining = 16 * 1024 * 1024;
        const auto length = ::flistxattr(source, nullptr, 0, 0);
        if (length < 0) return errno;
        if (length == 0) return 0;
        if (static_cast<std::size_t>(length) > max_names) return E2BIG;
        std::vector<char> names(static_cast<std::size_t>(length));
        const auto read = ::flistxattr(source, names.data(), names.size(), 0);
        if (read != length) return read < 0 ? errno : ESTALE;
        if (names.back() != 0) return EIO;
        std::vector<std::string_view> ordered;
        for (std::size_t i = 0; i < names.size();) {
            const std::string_view name(names.data() + i);
            if (name.empty()) return EIO;
            ordered.push_back(name);
            i += name.size() + 1;
        }
        std::ranges::sort(ordered);
        core::Sha256 proof;
        constexpr std::string_view prefix = "VO-VE:macOS:xattrs:1";
        proof.update(std::as_bytes(std::span(prefix)));
        proof.update(std::as_bytes(std::span(digest)));
        std::vector<std::byte> bytes;
        for (const auto name : ordered) {
            const auto size = ::fgetxattr(source, name.data(), nullptr, 0, 0, 0);
            if (size < 0) return errno;
            if (static_cast<std::size_t>(size) > remaining) return E2BIG;
            remaining -= static_cast<std::size_t>(size);
            bytes.resize(static_cast<std::size_t>(size));
            const auto count = ::fgetxattr(source, name.data(), bytes.data(), bytes.size(), 0, 0);
            if (count != size) return count < 0 ? errno : ESTALE;
            if (target >= 0 &&
                ::fsetxattr(target, name.data(), bytes.data(), bytes.size(), 0, 0) != 0) {
                return errno;
            }
            proof.update(std::as_bytes(std::span(name.data(), name.size() + 1)));
            const auto value_hash = core::sha256(bytes);
            proof.update(std::as_bytes(std::span(value_hash)));
            // Copies write attributes in this exact order. During restart only,
            // recognize a fully written prefix while still reading the entire source.
            if (prefix_check && proof.digest() == prefix_check->observed)
                prefix_check->matches = true;
        }
        digest = proof.digest();
        return 0;
    } catch (...) {
        return ENOMEM;
    }
}

inline int copy_attributes(int source, int target, core::Sha256Digest &digest) noexcept {
    auto actual = digest;
    if (const int code = attribute_proof(source, digest, target)) return code;
    if (const int code = attribute_proof(target, actual)) return code;
    return actual == digest ? 0 : EIO;
}

inline int directory_attributes(const std::filesystem::path &path, core::Sha256Digest &digest,
                                const std::filesystem::path *destination = nullptr,
                                AttributePrefix *prefix_check = nullptr) noexcept {
    constexpr int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
    const int fd = ::open(path.c_str(), flags);
    if (fd < 0) return errno;
    int result{};
    if (destination) {
        const int to = ::open(destination->c_str(), flags);
        result = to < 0 ? errno : copy_attributes(fd, to, digest);
        if (to >= 0) ::close(to);
    } else {
        result = attribute_proof(fd, digest, -1, prefix_check);
    }
    ::close(fd);
    return result;
}

} // namespace vove::fileops::posix
