#pragma once

#include "remote_protocol.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace vove::platform::windows_detail {

inline bool unc_prefix(const std::wstring_view path, const std::wstring_view prefix) noexcept {
    return path.size() >= prefix.size() &&
           CompareStringOrdinal(path.data(), static_cast<int>(prefix.size()), prefix.data(),
                                static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

// Keep the full suffix, including a subdirectory used as the root of a mapped drive.
// Never normalize "." or ".." through a potentially different physical directory.
inline std::optional<std::wstring> direct_unc(std::wstring text) {
    std::ranges::replace(text, L'/', L'\\');
    if (unc_prefix(text, LR"(\\?\UNC\)")) {
        text = LR"(\\)" + text.substr(8);
    }
    if (!text.starts_with(LR"(\\)") || text.starts_with(LR"(\\?\)") ||
        text.starts_with(LR"(\\.\)")) return {};
    if (text.ends_with(L'\\')) text.pop_back();
    const auto server_end = text.find(L'\\', 2);
    if (server_end == std::wstring::npos || server_end + 1 >= text.size()) return {};
    for (std::size_t begin = 2; begin <= text.size();) {
        const auto end = text.find(L'\\', begin);
        const auto part = std::wstring_view(text).substr(begin, end - begin);
        if (part.empty() || part.ends_with(L'.') || part.ends_with(L' ') ||
            part.find_first_of(L":*?\"<>|") != part.npos ||
            std::ranges::any_of(part, [](const wchar_t c) { return c < L' '; })) return {};
        if (end == text.npos) break;
        begin = end + 1;
    }
    return text;
}

inline std::wstring unc_share(const std::wstring &unc) {
    const auto server_end = unc.find(L'\\', 2);
    return unc.substr(0, unc.find(L'\\', server_end + 1));
}

inline std::optional<std::wstring> expand_mapped_suffix(const std::wstring &mapping,
                                                        const std::wstring_view suffix) {
    const auto base = direct_unc(mapping);
    if (!base || suffix.empty() || suffix.front() != L'\\' ||
        suffix.starts_with(LR"(\\)")) return {};
    return direct_unc(*base + std::wstring(suffix));
}

inline std::optional<std::wstring> canonical_smb_unc(const std::filesystem::path &path) {
    auto text = path.native();
    std::ranges::replace(text, L'/', L'\\');
    if (auto unc = direct_unc(text)) return unc;
    if (unc_prefix(text, LR"(\\?\)")) text.erase(0, 4);
    if (text.size() < 3 || text[1] != L':' || text[2] != L'\\' ||
        !((text[0] >= L'A' && text[0] <= L'Z') || (text[0] >= L'a' && text[0] <= L'z'))) {
        return {};
    }
    const auto drive = text.substr(0, 3);
    if (GetDriveTypeW(drive.c_str()) != DRIVE_REMOTE) return {};
    // Query only an existing mapping in this logon session. No connection or credential UI.
    const auto mpr = LoadLibraryExW(L"mpr.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mpr) return {};
    using Query = DWORD(WINAPI *)(LPCWSTR, LPWSTR, LPDWORD);
    const auto query = std::bit_cast<Query>(GetProcAddress(mpr, "WNetGetConnectionW"));
    std::array<wchar_t, 32768> connection{};
    DWORD chars = static_cast<DWORD>(connection.size());
    const wchar_t device[]{text[0], L':', L'\0'};
    const auto ok = query && query(device, connection.data(), &chars) == NO_ERROR;
    FreeLibrary(mpr);
    if (!ok) return {};
    return expand_mapped_suffix(connection.data(), std::wstring_view(text).substr(2));
}

inline bool verified_smb_handle(const HANDLE handle) noexcept {
    FILE_REMOTE_PROTOCOL_INFO remote{};
    return GetFileInformationByHandleEx(handle, FileRemoteProtocolInfo, &remote, sizeof(remote)) &&
           is_smb_remote_protocol(remote);
}

inline std::optional<bool> same_unc_path(const std::filesystem::path &left,
                                         const std::filesystem::path &right) {
    auto a = direct_unc(left.native());
    auto b = direct_unc(right.native());
    if (!a && !b) return {};
    if (!a) a = canonical_smb_unc(left);
    if (!b) b = canonical_smb_unc(right);
    if (!a || !b) return false;
    const auto ar = unc_share(*a), br = unc_share(*b);
    return CompareStringOrdinal(ar.c_str(), -1, br.c_str(), -1, TRUE) == CSTR_EQUAL &&
           std::wstring_view(*a).substr(ar.size()) == std::wstring_view(*b).substr(br.size());
}

inline std::string smb_storage_key(const std::wstring &unc, const DWORD volume) {
    if (!volume) return {};
    auto share = unc_share(unc);
    // ASCII server/share names are case-insensitive. For other spellings prefer a conservative
    // mismatch to merging two potentially distinct namespaces.
    for (auto &c : share) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    const auto bytes = std::filesystem::path(share).u8string();
    return "win-smb:" + std::to_string(volume) + ":" + std::string(bytes.begin(), bytes.end());
}

} // namespace vove::platform::windows_detail
