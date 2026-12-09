#pragma once

#include "vove/core/reserved_names.hpp"
#include "vove/platform/read_only_source.hpp"
#include "../platform/windows/smb_path.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <winternl.h>

#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vove::fileops::detail {

// Only normalized UNC paths are persisted. In particular a mapped drive letter
// is never an anchor, and a server name without the share is not a storage root.
inline std::filesystem::path trash_unc_share(const std::filesystem::path &path) {
    if (!path.native().starts_with(LR"(\\?\UNC\)") || path.native().find(L'/') != std::wstring::npos)
        return {};
    const auto unc = platform::windows_detail::direct_unc(path.native());
    if (!unc) return {};
    return std::filesystem::path(LR"(\\?\UNC\)" + platform::windows_detail::unc_share(*unc).substr(2));
}

inline bool same_trash_path(const std::filesystem::path &a, const std::filesystem::path &b) {
    return !a.empty() && !b.empty() && a.native().size() == b.native().size() &&
           CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

inline bool ordinary_share_parent(const std::filesystem::path &parent) {
    const auto share = trash_unc_share(parent);
    return !share.empty() && parent.has_filename() &&
           std::ranges::none_of(parent, [](const auto &part) {
               return core::is_internal_filename(part.u8string());
           });
}

inline bool within_share_parent(const std::filesystem::path &parent, const std::filesystem::path &path) {
    if (!ordinary_share_parent(parent) || !ordinary_share_parent(path)) return false;
    const auto relative = path.lexically_relative(parent);
    return !relative.empty() && *relative.begin() != "..";
}

inline bool trash_smb_key_matches(const std::string_view key, const std::filesystem::path &path) {
    constexpr std::string_view prefix = "win-smb:";
    const auto separator = key.find(':', prefix.size());
    if (!key.starts_with(prefix) || separator == key.npos || trash_unc_share(path).empty()) return false;
    DWORD volume{};
    const auto [end, error] = std::from_chars(key.data() + prefix.size(), key.data() + separator, volume);
    const auto unc = platform::windows_detail::direct_unc(path.native());
    return volume != 0 && error == std::errc{} && end == key.data() + separator &&
           platform::windows_detail::smb_storage_key(*unc, volume) == key;
}

inline std::filesystem::path share_vault(const std::filesystem::path &parent, const std::wstring &sid) {
    return ordinary_share_parent(parent)
               ? parent / (std::wstring(core::kTrashVaultDirectoryNameWide) + L"-user-" + sid)
               : std::filesystem::path{};
}

struct TrashSmbLocation {
    std::filesystem::path path;
    std::filesystem::path share;
    std::string key;
    struct Close { void operator()(HANDLE h) const noexcept { CloseHandle(h); } };
    using Handle = std::unique_ptr<void, Close>;
    Handle handle;
    bool directory{};
};

inline std::optional<TrashSmbLocation> trash_smb_location(const std::filesystem::path &path,
                                                         const bool pin = false,
                                                         std::string *why = nullptr) {
    const auto fail = [&](std::string reason) -> std::optional<TrashSmbLocation> {
        if (why) *why = std::move(reason);
        return {};
    };
    const auto requested = platform::windows_detail::canonical_smb_unc(path);
    if (!requested) return fail("SMB Trash could not resolve the requested UNC or drive mapping");
    const auto handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | (pin ? 0U : FILE_SHARE_DELETE), nullptr,
                                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return fail("SMB Trash could not open the path: Windows error " +
                                                   std::to_string(GetLastError()));
    TrashSmbLocation::Handle lease{handle};
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &attributes, sizeof(attributes)) ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return fail("SMB Trash could not verify a physical non-reparse object");
    auto key = platform::storage_identity(reinterpret_cast<platform::NativeFileObject>(handle));
    if (key.empty()) return fail("SMB Trash could not determine the opened object's storage identity");
    std::array<wchar_t, 32768> buffer{};
    const auto length = GetFinalPathNameByHandleW(handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                                                   FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (length == 0 || length >= buffer.size()) return fail("SMB Trash final UNC is unavailable: Windows error " +
                                                            std::to_string(GetLastError()));
    std::filesystem::path resolved(std::wstring(buffer.data(), length));
    auto share = trash_unc_share(resolved);
    const auto final = platform::windows_detail::direct_unc(resolved.native());
    if (!final || !platform::windows_detail::same_unc_path(*requested, *final).value_or(false))
        return fail("SMB Trash requested path differs from the normalized UNC of the open handle");
    if (!trash_smb_key_matches(key, resolved)) return fail("SMB Trash identity does not match the normalized share");
    resolved = std::filesystem::path(LR"(\\?\UNC\)" + final->substr(2));
    return TrashSmbLocation{std::move(resolved), std::move(share), std::move(key), std::move(lease),
                            (attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0};
}

using SmbParentPins = std::vector<TrashSmbLocation::Handle>;

inline TrashSmbLocation::Handle create_exclusive_writer(const std::filesystem::path &path) {
    const auto handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES | DELETE, 0, nullptr, CREATE_NEW,
                                    FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    return TrashSmbLocation::Handle{handle == INVALID_HANDLE_VALUE ? nullptr : handle};
}

inline std::optional<SmbParentPins> pin_smb_parents(const std::filesystem::path &parent,
                                                    const std::string &key) {
    if (!ordinary_share_parent(parent)) return std::nullopt;
    const auto share = trash_unc_share(parent);
    auto ancestor = share;
    SmbParentPins pins;
    if (parent == share) {
        auto root = trash_smb_location(share, true);
        if (!root || !root->directory || root->key != key) return std::nullopt;
        pins.push_back(std::move(root->handle));
        return pins;
    }
    for (const auto &part : parent.lexically_relative(share)) {
        ancestor /= part;
        auto pinned = trash_smb_location(ancestor, true);
        if (!pinned || !pinned->directory || pinned->key != key) return std::nullopt;
        pins.push_back(std::move(pinned->handle));
    }
    return pins;
}

inline bool verified_share_vault(const std::filesystem::path &vault, const std::wstring &sid,
                                 const std::string &key) {
    const auto share = trash_unc_share(vault);
    if (share.empty() || vault != share_vault(vault.parent_path(), sid)) return false;
    const auto actual = trash_smb_location(vault);
    return actual && same_trash_path(actual->path, vault) && (key.empty() || actual->key == key);
}

inline bool smb_trash_connection_user(const std::filesystem::path &parent, PSID owner, std::string &reason);

// Never infer the connected SMB principal from the owner of the source,
// its parent, or a pre-existing directory with our reserved name.
inline bool smb_trash_user_sid(const std::filesystem::path &parent, const std::string &key,
                              std::wstring &sid, std::string &reason) {
    auto chain = pin_smb_parents(parent, key);
    if (!chain || chain->empty()) {
        reason = "SMB Trash could not pin the selected object's parent on the recorded share";
        return false;
    }
    static std::atomic_uint64_t sequence{};
    std::wstring leaf = L".vove-trash-564f5645-probe-" + std::to_wstring(GetCurrentProcessId()) +
                        L"-" + std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++sequence);
    UNICODE_STRING name{};
    name.Buffer = leaf.data();
    name.Length = name.MaximumLength = static_cast<USHORT>(leaf.size() * sizeof(wchar_t));
    OBJECT_ATTRIBUTES attributes{};
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, chain->back().get(), nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE raw{};
    const auto create = std::bit_cast<decltype(&NtCreateFile)>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateFile"));
    if (!create || create(&raw, READ_CONTROL | DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
            &attributes, &io, nullptr, FILE_ATTRIBUTE_DIRECTORY, 0, FILE_CREATE,
            FILE_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE | FILE_SYNCHRONOUS_IO_NONALERT |
            FILE_OPEN_REPARSE_POINT, nullptr, 0) < 0) {
        reason = "SMB Trash could not create an exclusive empty owner probe in the selected parent";
        return false;
    }
    TrashSmbLocation::Handle probe{raw};
    PSID owner{};
    PSECURITY_DESCRIPTOR descriptor{};
    if (platform::storage_identity(reinterpret_cast<platform::NativeFileObject>(raw)) != key ||
        GetSecurityInfo(raw, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr,
                        nullptr, nullptr, &descriptor) != ERROR_SUCCESS) {
        reason = "SMB Trash could not verify the share and owner of its new empty probe";
        return false;
    }
    struct Free { void operator()(void *p) const noexcept { LocalFree(p); } };
    std::unique_ptr<void, Free> security{descriptor};
    LPWSTR text{};
    if (!owner || !IsValidSid(owner) || !ConvertSidToStringSidW(owner, &text)) {
        reason = "SMB Trash owner probe did not provide a valid server account SID";
        return false;
    }
    std::unique_ptr<void, Free> storage{text};
    if (!std::wstring_view(text).starts_with(L"S-1-5-21-") ||
        *GetSidSubAuthorityCount(owner) != 5) {
        reason = "SMB Trash owner probe did not identify a server account";
        return false;
    }
    if (!smb_trash_connection_user(parent, owner, reason)) return false;
    sid = text;
    return true;
}

inline bool smb_trash_connection_user(const std::filesystem::path &parent, PSID owner,
                                     std::string &reason) {
    // Default owner may be a group. Bind it to the account of the existing
    // connection and let the named server resolve that account to a user SID.
    const auto unc = platform::windows_detail::direct_unc(parent.native());
    if (!unc || !owner || !IsValidSid(owner) || *GetSidSubAuthorityCount(owner) != 5) return false;
    const auto share = platform::windows_detail::unc_share(*unc);
    const auto server = share.substr(0, share.find(L'\\', 2));
    const auto mpr = LoadLibraryExW(L"mpr.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using QueryUser = DWORD(WINAPI *)(LPCWSTR, LPWSTR, LPDWORD);
    const auto query = mpr ? std::bit_cast<QueryUser>(GetProcAddress(mpr, "WNetGetUserW")) : nullptr;
    std::array<wchar_t, 1024> account{}, domain{};
    DWORD chars = static_cast<DWORD>(account.size());
    const bool connected = query && query(share.c_str(), account.data(), &chars) == NO_ERROR;
    if (mpr) FreeLibrary(mpr);
    alignas(DWORD) std::array<std::byte, SECURITY_MAX_SID_SIZE> resolved{};
    DWORD size = static_cast<DWORD>(resolved.size()), domain_size = static_cast<DWORD>(domain.size());
    SID_NAME_USE type{};
    const auto resolves_owner = [&](const wchar_t *name) {
        size = static_cast<DWORD>(resolved.size());
        domain_size = static_cast<DWORD>(domain.size());
        return LookupAccountNameW(server.c_str(), name, resolved.data(), &size, domain.data(),
                                  &domain_size, &type) && type == SidTypeUser && EqualSid(owner, resolved.data());
    };
    bool matched = connected && account[0] && resolves_owner(account.data());
    if (connected && !matched) {
        // A workgroup connection can report CLIENT\login while the NAS maps it to
        // SERVER\login. Accept only the client's own qualifier and a server SID round trip.
        std::array<wchar_t, MAX_COMPUTERNAME_LENGTH + 1> computer{};
        DWORD length = static_cast<DWORD>(computer.size());
        const std::wstring login(account.data());
        const auto slash = login.find(L'\\');
        std::array<wchar_t, 1024> owner_name{}, owner_domain{};
        DWORD n = static_cast<DWORD>(owner_name.size()), d = static_cast<DWORD>(owner_domain.size());
        if (slash != login.npos && slash != 0 && slash + 1 < login.size() &&
            GetComputerNameW(computer.data(), &length) &&
            same_trash_path(login.substr(0, slash), computer.data()) &&
            LookupAccountSidW(server.c_str(), owner, owner_name.data(), &n, owner_domain.data(), &d, &type) &&
            type == SidTypeUser && same_trash_path(owner_domain.data(), server.substr(2)) &&
            same_trash_path(owner_name.data(), login.substr(slash + 1))) {
            const auto qualified = std::wstring(owner_domain.data()) + L"\\" + owner_name.data();
            matched = resolves_owner(qualified.c_str());
        }
    }
    if (!matched ||
        *GetSidSubAuthority(owner, 4) == DOMAIN_USER_RID_GUEST) {
        reason = "SMB Trash could not bind the server owner to a non-guest user of this connection";
        return false;
    }
    return true;
}

} // namespace vove::fileops::detail
