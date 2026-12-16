#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

#include "trash_security.hpp"

#include "windows/file_identity.hpp"
#include "windows/file_time.hpp"
#include "windows/smb_path.hpp"

#include <algorithm>
#include <cstddef>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#if defined(VOVE_TRASH_COORDINATOR_TEST_HOOKS)
#include <atomic>
#endif

namespace vove::fileops::detail {
namespace {

#if defined(VOVE_TRASH_COORDINATOR_TEST_HOOKS)
std::atomic<TrashDirectoryCreateHook> directory_create_hook{};
std::atomic<LegacyTrashOwnerObservationHook> legacy_owner_observation_hook{};
thread_local DWORD next_capture_open_error{};
#endif

class ScopedHandle final {
  public:
    explicit ScopedHandle(const HANDLE value = INVALID_HANDLE_VALUE) noexcept : value_(value) {}
    ~ScopedHandle() {
        if (value_ != INVALID_HANDLE_VALUE) {
            static_cast<void>(CloseHandle(value_));
        }
    }
    ScopedHandle(const ScopedHandle &) = delete;
    ScopedHandle &operator=(const ScopedHandle &) = delete;
    ScopedHandle(ScopedHandle &&other) noexcept
        : value_(std::exchange(other.value_, INVALID_HANDLE_VALUE)) {}
    ScopedHandle &operator=(ScopedHandle &&other) noexcept {
        if (this != &other) {
            if (value_ != INVALID_HANDLE_VALUE) {
                static_cast<void>(CloseHandle(value_));
            }
            value_ = std::exchange(other.value_, INVALID_HANDLE_VALUE);
        }
        return *this;
    }
    [[nodiscard]] HANDLE get() const noexcept {
        return value_;
    }
    [[nodiscard]] bool valid() const noexcept {
        return value_ != INVALID_HANDLE_VALUE;
    }
    [[nodiscard]] HANDLE release() noexcept {
        return std::exchange(value_, INVALID_HANDLE_VALUE);
    }

  private:
    HANDLE value_{INVALID_HANDLE_VALUE};
};

class ScopedLocal final {
  public:
    explicit ScopedLocal(HLOCAL value = nullptr) noexcept : value_(value) {}
    ~ScopedLocal() {
        if (value_ != nullptr) {
            static_cast<void>(LocalFree(value_));
        }
    }
    ScopedLocal(const ScopedLocal &) = delete;
    ScopedLocal &operator=(const ScopedLocal &) = delete;
    [[nodiscard]] HLOCAL get() const noexcept {
        return value_;
    }

  private:
    HLOCAL value_{};
};

OperationStatus status_from_error(const DWORD error) noexcept {
    if (error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD) {
        return OperationStatus::permission_denied;
    }
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        return OperationStatus::not_found;
    }
    if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) {
        return OperationStatus::file_in_use;
    }
    return OperationStatus::io_error;
}

TrashSecurityResult security_failure(const OperationStatus status, std::string detail) {
    return {.status = status,
            .snapshot = {},
            .original_sddl_utf8 = {},
            .detail_utf8 = std::move(detail)};
}

TrashSecurityResult security_success(SourceSnapshot snapshot, std::string original_sddl = {}) {
    return {.status = OperationStatus::success,
            .snapshot = std::move(snapshot),
            .original_sddl_utf8 = std::move(original_sddl),
            .detail_utf8 = {}};
}

std::string windows_error_detail(const char *prefix, const DWORD error) {
    return std::string(prefix) + ": Windows error " + std::to_string(error);
}

std::optional<std::string> utf8_from_wide(const std::wstring_view value) {
    if (value.empty()) {
        return std::string{};
    }
    if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    const auto required =
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (required <= 0) {
        return std::nullopt;
    }
    std::string result(static_cast<std::size_t>(required), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), result.data(), required, nullptr,
                            nullptr) != required) {
        return std::nullopt;
    }
    return result;
}

std::optional<std::wstring> wide_from_utf8(const std::string_view value) {
    if (value.empty() || value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    const auto required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                              static_cast<int>(value.size()), nullptr, 0);
    if (required <= 0) {
        return std::nullopt;
    }
    std::wstring result(static_cast<std::size_t>(required), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), result.data(), required) != required) {
        return std::nullopt;
    }
    return result;
}

struct CurrentUserSid {
    std::vector<std::byte> token_user;
    PSID sid{};
    std::wstring text;
};

std::optional<CurrentUserSid> current_user_sid(std::string &detail) {
    HANDLE raw_token{};
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw_token) == FALSE) {
        detail = windows_error_detail("current user token is unavailable", GetLastError());
        return std::nullopt;
    }
    ScopedHandle token(raw_token);
    DWORD bytes{};
    static_cast<void>(GetTokenInformation(token.get(), TokenUser, nullptr, 0, &bytes));
    if (bytes == 0) {
        detail = windows_error_detail("current user SID size is unavailable", GetLastError());
        return std::nullopt;
    }
    CurrentUserSid result;
    result.token_user.resize(bytes);
    if (GetTokenInformation(token.get(), TokenUser, result.token_user.data(), bytes, &bytes) ==
        FALSE) {
        detail = windows_error_detail("current user SID is unavailable", GetLastError());
        return std::nullopt;
    }
    result.sid = reinterpret_cast<TOKEN_USER *>(result.token_user.data())->User.Sid;
    LPWSTR text{};
    if (ConvertSidToStringSidW(result.sid, &text) == FALSE) {
        detail = windows_error_detail("current user SID cannot be encoded", GetLastError());
        return std::nullopt;
    }
    ScopedLocal text_owner(text);
    result.text = text;
    return result;
}

std::optional<ScopedHandle> open_verified_file(const std::filesystem::path &path,
                                               const SourceSnapshot &expected, const DWORD access,
                                               std::string &detail,
                                               const bool allow_revision_advance = false,
                                               const bool directory = false,
                                               OperationStatus *capture_failure = nullptr) {
    // Only initial ACL capture distinguishes OS failures from verification conflicts.
    const auto api_failure = [&](const char *reason, const DWORD error) {
        if (capture_failure) *capture_failure = status_from_error(error);
        detail = windows_error_detail(reason, error);
        return std::nullopt;
    };
    const DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT |
                        (directory ? FILE_FLAG_BACKUP_SEMANTICS : FILE_ATTRIBUTE_NORMAL);
    const auto open_target = [&]() -> HANDLE {
#if defined(VOVE_TRASH_COORDINATOR_TEST_HOOKS)
        if (capture_failure && next_capture_open_error != ERROR_SUCCESS) {
            SetLastError(std::exchange(next_capture_open_error, DWORD{}));
            return INVALID_HANDLE_VALUE;
        }
#endif
        return CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, flags, nullptr);
    };
    ScopedHandle handle(open_target());
    if (!handle.valid()) {
        return api_failure("trash security target could not be opened", GetLastError());
    }
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    const auto expected_directory = directory ? FILE_ATTRIBUTE_DIRECTORY : 0U;
    if (GetFileInformationByHandleEx(handle.get(), FileAttributeTagInfo, &attributes,
                                     sizeof(attributes)) == FALSE) {
        return api_failure("trash security target attributes are unavailable", GetLastError());
    }
    if ((attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != expected_directory) {
        detail = directory ? "trash security target is not a physical directory"
                           : "trash security target is not a physical regular file";
        return std::nullopt;
    }
    FILE_BASIC_INFO basic{};
    FILE_STANDARD_INFO standard{};
    if (GetFileInformationByHandleEx(handle.get(), FileBasicInfo, &basic, sizeof(basic)) == FALSE ||
        GetFileInformationByHandleEx(handle.get(), FileStandardInfo, &standard, sizeof(standard)) ==
            FALSE) {
        return api_failure("trash security identity is unavailable", GetLastError());
    }
    if (standard.EndOfFile.QuadPart < 0) {
        detail = "trash security target has an invalid size";
        return std::nullopt;
    }
    const auto identity =
        platform::windows_detail::query_file_identity(handle.get(), basic.ChangeTime);
    const auto &actual =
        platform::windows_detail::matching_revision(identity, expected.source_revision_utf8);
    const auto same_revision = actual == expected.source_revision_utf8;
    const auto same_identity = allow_revision_advance && !actual.empty() &&
                               same_object_identity(actual, expected.source_revision_utf8);
    const auto size_bytes =
        directory ? 0U : static_cast<std::uint64_t>(standard.EndOfFile.QuadPart);
    const auto same_modified_time = platform::windows_detail::filetime_to_unix_ns(
                                        basic.LastWriteTime) == expected.modified_unix_ns;
    if ((!same_revision && !same_identity) || size_bytes != expected.size_bytes ||
        (!same_modified_time && !same_identity)) {
        if (capture_failure && actual.empty() && identity.error != ERROR_SUCCESS) {
            return api_failure("trash security identity is unavailable", identity.error);
        }
        detail = "trash security target changed after it was verified";
        return std::nullopt;
    }
    return handle;
}

std::optional<SourceSnapshot> snapshot_from_handle(const HANDLE handle, std::string &detail,
                                                   const bool directory = false) {
    FILE_BASIC_INFO basic{};
    FILE_STANDARD_INFO standard{};
    if (GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) == FALSE ||
        GetFileInformationByHandleEx(handle, FileStandardInfo, &standard, sizeof(standard)) ==
            FALSE) {
        detail = windows_error_detail("trash security snapshot is unavailable", GetLastError());
        return std::nullopt;
    }
    const auto identity = platform::windows_detail::query_file_identity(handle, basic.ChangeTime);
    const auto revision = platform::windows_detail::preferred_revision(identity);
    if (revision.empty() || standard.EndOfFile.QuadPart < 0) {
        detail = "trash security snapshot lacks a strong identity";
        return std::nullopt;
    }
    return SourceSnapshot{
        .size_bytes = directory ? 0U : static_cast<std::uint64_t>(standard.EndOfFile.QuadPart),
        .modified_unix_ns = platform::windows_detail::filetime_to_unix_ns(basic.LastWriteTime),
        .source_revision_utf8 = revision};
}

bool same_acl(const PACL actual, const PACL expected) {
    if (actual == nullptr || expected == nullptr || actual->AclRevision != expected->AclRevision ||
        actual->AceCount != expected->AceCount) {
        return false;
    }
    for (DWORD index{}; index < actual->AceCount; ++index) {
        void *raw_actual{};
        void *raw_expected{};
        if (GetAce(actual, index, &raw_actual) == FALSE ||
            GetAce(expected, index, &raw_expected) == FALSE) {
            return false;
        }
        const auto *actual_header = static_cast<const ACE_HEADER *>(raw_actual);
        const auto *expected_header = static_cast<const ACE_HEADER *>(raw_expected);
        if (actual_header->AceSize < sizeof(ACE_HEADER) ||
            actual_header->AceSize != expected_header->AceSize ||
            std::memcmp(raw_actual, raw_expected, actual_header->AceSize) != 0) {
            return false;
        }
    }
    return true;
}

using SimpleFileGrants = std::vector<std::vector<std::byte>>;

std::optional<SimpleFileGrants> simple_allow_file_grants(const PACL acl) {
    if (acl == nullptr || IsValidAcl(acl) == FALSE)
        return std::nullopt;
    SimpleFileGrants grants;
    grants.reserve(acl->AceCount);
    for (DWORD index{}; index < acl->AceCount; ++index) {
        void *raw{};
        if (GetAce(acl, index, &raw) == FALSE)
            return std::nullopt;
        const auto *ace = static_cast<const ACCESS_ALLOWED_ACE *>(raw);
        constexpr auto sid_offset = offsetof(ACCESS_ALLOWED_ACE, SidStart);
        constexpr auto minimum_sid_bytes = offsetof(SID, SubAuthority);
        if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE ||
            (ace->Header.AceFlags & ~INHERITED_ACE) != 0 ||
            ace->Header.AceSize < sid_offset + minimum_sid_bytes) {
            return std::nullopt;
        }
        const auto *sid = reinterpret_cast<const SID *>(&ace->SidStart);
        const auto sid_bytes = GetSidLengthRequired(sid->SubAuthorityCount);
        if (sid_offset + sid_bytes != ace->Header.AceSize ||
            IsValidSid(const_cast<SID *>(sid)) == FALSE) {
            return std::nullopt;
        }
        const auto *bytes = static_cast<const std::byte *>(raw);
        grants.emplace_back(bytes, bytes + ace->Header.AceSize);
        grants.back()[offsetof(ACE_HEADER, AceFlags)] = std::byte{};
    }
    // Preserve every mask, SID and duplicate grant; only provenance and order are representation.
    std::sort(grants.begin(), grants.end());
    return grants;
}

bool same_preserved_file_acl(const HANDLE handle, const PACL actual, const PACL expected) {
    if (same_acl(actual, expected))
        return true;
    if (actual == nullptr || expected == nullptr || actual->AclRevision != expected->AclRevision ||
        actual->AceCount != expected->AceCount)
        return false;
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &attributes,
                                     sizeof(attributes)) == FALSE ||
        (attributes.FileAttributes &
         (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) != 0) {
        return false;
    }
    const auto actual_grants = simple_allow_file_grants(actual);
    const auto expected_grants = simple_allow_file_grants(expected);
    return actual_grants && expected_grants && *actual_grants == *expected_grants;
}

bool read_dacl(PSECURITY_DESCRIPTOR sd, PACL &acl, SECURITY_DESCRIPTOR_CONTROL &control) {
    BOOL present{}, defaulted{};
    DWORD revision{};
    return sd && GetSecurityDescriptorDacl(sd, &present, &acl, &defaulted) && present && acl &&
           IsValidAcl(acl) && GetSecurityDescriptorControl(sd, &control, &revision);
}

PSECURITY_DESCRIPTOR decode_descriptor(const std::string &sddl) {
    const auto text = wide_from_utf8(sddl);
    PSECURITY_DESCRIPTOR sd{};
    return text && ConvertStringSecurityDescriptorToSecurityDescriptorW(text->c_str(),
               SDDL_REVISION_1, &sd, nullptr) ? sd : nullptr;
}

// Model only unconditional allow ACEs inherited by both files and directories. No generic
// mapping, creator substitution, propagation exception, ACE reordering or grant merging.
const ACCESS_ALLOWED_ACE *simple_ace(const PACL acl, DWORD index) {
    void *raw{};
    if (!GetAce(acl, index, &raw)) return nullptr;
    const auto *ace = static_cast<ACCESS_ALLOWED_ACE *>(raw);
    constexpr auto sid_offset = offsetof(ACCESS_ALLOWED_ACE, SidStart);
    if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE ||
        ace->Header.AceSize < sid_offset + offsetof(SID, SubAuthority) ||
        (ace->Mask & (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL | MAXIMUM_ALLOWED))) return nullptr;
    auto sid = reinterpret_cast<SID *>(const_cast<DWORD *>(&ace->SidStart));
    if (sid_offset + GetSidLengthRequired(sid->SubAuthorityCount) != ace->Header.AceSize ||
        !IsValidSid(sid) || IsWellKnownSid(sid, WinCreatorOwnerSid) ||
        IsWellKnownSid(sid, WinCreatorGroupSid) || IsWellKnownSid(sid, WinCreatorOwnerServerSid) ||
        IsWellKnownSid(sid, WinCreatorGroupServerSid)) return nullptr;
    return ace;
}

bool inherited_only(const PACL child, bool directory) {
    constexpr BYTE both = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
    if (!child || !child->AceCount) return false;
    for (DWORD i = 0; i != child->AceCount; ++i) {
        const auto *ace = simple_ace(child, i);
        if (!ace || ace->Header.AceFlags != (INHERITED_ACE | (directory ? both : 0))) return false;
    }
    return true;
}

bool inheritance_reproduces(PSECURITY_DESCRIPTOR parent, PSECURITY_DESCRIPTOR child, bool directory) {
    PACL from{}, to{};
    SECURITY_DESCRIPTOR_CONTROL pc{}, cc{};
    if (!read_dacl(child, to, cc)) return false;
    if (cc & SE_DACL_PROTECTED) return true;
    if (!read_dacl(parent, from, pc) || from->AclRevision != to->AclRevision ||
        !inherited_only(to, directory)) return false;
    constexpr BYTE both = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
    DWORD n{};
    for (DWORD i = 0; i != from->AceCount; ++i) {
        const auto *ace = simple_ace(from, i);
        if (!ace) return false;
        const auto flags = ace->Header.AceFlags & ~INHERITED_ACE;
        if (!flags) continue;
        if (flags != both || n == to->AceCount) return false;
        const auto *dest = simple_ace(to, n++);
        if (ace->Mask != dest->Mask ||
            !EqualSid(const_cast<DWORD *>(&ace->SidStart), const_cast<DWORD *>(&dest->SidStart))) return false;
    }
    return n == to->AceCount;
}

PSECURITY_DESCRIPTOR physical_parent_security(const std::filesystem::path &parent) {
    ScopedHandle handle(CreateFileW(parent.c_str(), READ_CONTROL | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    FILE_ATTRIBUTE_TAG_INFO attrs{};
    PSECURITY_DESCRIPTOR sd{};
    if (!handle.valid() || !GetFileInformationByHandleEx(handle.get(), FileAttributeTagInfo, &attrs, sizeof(attrs)) ||
        !(attrs.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (attrs.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        GetSecurityInfo(handle.get(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                        nullptr, nullptr, nullptr, nullptr, &sd) != ERROR_SUCCESS) return nullptr;
    return sd;
}

bool verify_exact_owned_dacl(const HANDLE handle, const std::wstring &descriptor_text,
                             const std::wstring &sid_text, std::string &detail,
                             const bool legacy_administrators_owner = false,
                             const bool server_owner = false) {
    PSECURITY_DESCRIPTOR raw_expected{};
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            descriptor_text.c_str(), SDDL_REVISION_1, &raw_expected, nullptr) == FALSE) {
        detail =
            windows_error_detail("expected trash security descriptor is invalid", GetLastError());
        return false;
    }
    ScopedLocal expected(raw_expected);
    BOOL expected_present{};
    BOOL expected_defaulted{};
    PACL expected_dacl{};
    SECURITY_DESCRIPTOR_CONTROL expected_control{};
    DWORD expected_revision{};
    if (GetSecurityDescriptorDacl(raw_expected, &expected_present, &expected_dacl,
                                  &expected_defaulted) == FALSE ||
        expected_present == FALSE || expected_dacl == nullptr ||
        IsValidAcl(expected_dacl) == FALSE ||
        GetSecurityDescriptorControl(raw_expected, &expected_control, &expected_revision) ==
            FALSE) {
        detail = "expected trash DACL is unavailable";
        return false;
    }

    PSID owner{};
    PACL actual_dacl{};
    PSECURITY_DESCRIPTOR raw_actual{};
    const auto error = GetSecurityInfo(handle, SE_FILE_OBJECT,
                                       OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                       &owner, nullptr, &actual_dacl, nullptr, &raw_actual);
    if (error != ERROR_SUCCESS) {
        detail = windows_error_detail("trash security could not be verified", error);
        return false;
    }
    ScopedLocal actual(raw_actual);
#if defined(VOVE_TRASH_COORDINATOR_TEST_HOOKS)
    if (legacy_administrators_owner) {
        if (const auto hook = legacy_owner_observation_hook.load(std::memory_order_acquire)) {
            hook(&owner);
        }
    }
#endif
    if (server_owner) {
        PSID expected_owner{};
        BOOL defaulted{};
        if (!GetSecurityDescriptorOwner(raw_expected, &expected_owner, &defaulted) ||
            !expected_owner || !owner || !EqualSid(expected_owner, owner)) {
            detail = "Trash directory owner differs from the verified server SID";
            return false;
        }
    } else {
        const auto user = current_user_sid(detail);
        const auto owner_matches = owner != nullptr && user &&
            (legacy_administrators_owner ? IsWellKnownSid(owner, WinBuiltinAdministratorsSid)
                                         : EqualSid(owner, user->sid)) != FALSE;
        if (!user || !owner_matches ||
            CompareStringOrdinal(user->text.c_str(), -1, sid_text.c_str(), -1, TRUE) != CSTR_EQUAL) {
            if (user) detail = "trash object has a foreign owner";
            return false;
        }
    }
    SECURITY_DESCRIPTOR_CONTROL control{};
    DWORD revision{};
    const auto expected_protected = (expected_control & SE_DACL_PROTECTED) != 0;
    if (actual_dacl == nullptr || IsValidAcl(actual_dacl) == FALSE ||
        GetSecurityDescriptorControl(raw_actual, &control, &revision) == FALSE ||
        ((control & SE_DACL_PROTECTED) != 0) != expected_protected ||
        !same_acl(actual_dacl, expected_dacl)) {
        LPWSTR actual_text{};
        LPWSTR expected_text{};
        static_cast<void>(ConvertSecurityDescriptorToStringSecurityDescriptorW(
            raw_actual, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &actual_text, nullptr));
        static_cast<void>(ConvertSecurityDescriptorToStringSecurityDescriptorW(
            raw_expected, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &expected_text, nullptr));
        ScopedLocal actual_text_owner(actual_text);
        ScopedLocal expected_text_owner(expected_text);
        const auto actual_utf8 =
            actual_text != nullptr ? utf8_from_wide(actual_text) : std::nullopt;
        const auto expected_utf8 =
            expected_text != nullptr ? utf8_from_wide(expected_text) : std::nullopt;
        detail = "trash object DACL differs from its exact saved policy";
        if (actual_utf8 && expected_utf8) {
            detail += ": actual=" + *actual_utf8 + " expected=" + *expected_utf8;
        }
        return false;
    }
    return true;
}

TrashSecurityResult apply_dacl(const std::filesystem::path &path, const SourceSnapshot &expected,
                               const std::wstring &sddl, const bool directory,
                               const bool allow_revision_advance) {
    std::string detail;
    auto handle = open_verified_file(path, expected, READ_CONTROL | WRITE_DAC, detail,
                                     allow_revision_advance, directory);
    if (!handle) {
        return security_failure(OperationStatus::conflict, std::move(detail));
    }
    PSECURITY_DESCRIPTOR raw_descriptor{};
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
                                                             &raw_descriptor, nullptr) == FALSE) {
        const auto error = GetLastError();
        return security_failure(
            status_from_error(error),
            windows_error_detail("trash security descriptor is invalid", error));
    }
    ScopedLocal descriptor(raw_descriptor);
    BOOL present{};
    BOOL defaulted{};
    PACL dacl{};
    SECURITY_DESCRIPTOR_CONTROL control{};
    DWORD revision{};
    if (GetSecurityDescriptorDacl(raw_descriptor, &present, &dacl, &defaulted) == FALSE ||
        present == FALSE || dacl == nullptr ||
        GetSecurityDescriptorControl(raw_descriptor, &control, &revision) == FALSE) {
        const auto error = GetLastError();
        return security_failure(status_from_error(error),
                                windows_error_detail("trash DACL is unavailable", error));
    }
    SECURITY_INFORMATION information = DACL_SECURITY_INFORMATION;
    information |= static_cast<SECURITY_INFORMATION>((control & SE_DACL_PROTECTED) != 0
                                                         ? PROTECTED_DACL_SECURITY_INFORMATION
                                                         : UNPROTECTED_DACL_SECURITY_INFORMATION);
    const auto error = SetSecurityInfo(handle->get(), SE_FILE_OBJECT, information, nullptr, nullptr,
                                       dacl, nullptr);
    if (error != ERROR_SUCCESS) {
        return security_failure(status_from_error(error),
                                windows_error_detail("trash DACL could not be applied", error));
    }
    auto snapshot = snapshot_from_handle(handle->get(), detail, directory);
    if (!snapshot) {
        return security_failure(OperationStatus::unknown_outcome, std::move(detail));
    }
    return security_success(std::move(*snapshot));
}

} // namespace

TrashDirectoryLease::TrashDirectoryLease(void *handle) noexcept : handle_(handle) {}

TrashDirectoryLease::~TrashDirectoryLease() {
    reset();
}

TrashDirectoryLease::TrashDirectoryLease(TrashDirectoryLease &&other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

TrashDirectoryLease &TrashDirectoryLease::operator=(TrashDirectoryLease &&other) noexcept {
    if (this != &other) {
        reset();
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

bool TrashDirectoryLease::valid() const noexcept {
    return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
}

void TrashDirectoryLease::reset() noexcept {
    if (valid()) {
        static_cast<void>(CloseHandle(static_cast<HANDLE>(handle_)));
    }
    handle_ = nullptr;
}

TrashSecurityResult capture_trash_security(const std::filesystem::path &path,
                                           const SourceSnapshot &expected, const bool directory,
                                           const bool allow_foreign_file_owner,
                                           const bool preserve_permissions) {
    std::string detail;
    auto failure = OperationStatus::conflict;
    auto handle = open_verified_file(path, expected, READ_CONTROL, detail, directory, directory,
                                     &failure);
    if (!handle) {
        return security_failure(failure, std::move(detail));
    }
    PSID owner{};
    PACL dacl{};
    PSECURITY_DESCRIPTOR raw_descriptor{};
    const auto error = GetSecurityInfo(handle->get(), SE_FILE_OBJECT,
                                       OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                           DACL_SECURITY_INFORMATION,
                                       &owner, nullptr, &dacl, nullptr, &raw_descriptor);
    if (error != ERROR_SUCCESS) {
        return security_failure(status_from_error(error),
                                windows_error_detail("source security could not be read", error));
    }
    ScopedLocal descriptor(raw_descriptor);
    const auto user = current_user_sid(detail);
    const auto foreign_owner = user && owner != nullptr && EqualSid(owner, user->sid) == FALSE;
    if (!user || owner == nullptr ||
        (foreign_owner && (!allow_foreign_file_owner || (directory && !preserve_permissions)))) {
        return security_failure(OperationStatus::permission_denied,
                                user ? "VO-VE Trash accepts only files owned by the current user"
                                     : std::move(detail));
    }
    BOOL dacl_present{};
    BOOL dacl_defaulted{};
    PACL descriptor_dacl{};
    if (GetSecurityDescriptorDacl(raw_descriptor, &dacl_present, &descriptor_dacl,
                                  &dacl_defaulted) == FALSE ||
        dacl_present == FALSE || descriptor_dacl == nullptr ||
        IsValidAcl(descriptor_dacl) == FALSE) {
        return security_failure(OperationStatus::invalid_request,
                                "VO-VE Trash does not accept a source with a NULL DACL");
    }
    LPWSTR raw_sddl{};
    const bool preserve = foreign_owner || preserve_permissions;
    const SECURITY_INFORMATION information = preserve
        ? OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION
        : DACL_SECURITY_INFORMATION;
    if (ConvertSecurityDescriptorToStringSecurityDescriptorW(raw_descriptor, SDDL_REVISION_1,
                                                             information, &raw_sddl,
                                                             nullptr) == FALSE) {
        const auto conversion_error = GetLastError();
        return security_failure(
            status_from_error(conversion_error),
            windows_error_detail("source DACL could not be encoded", conversion_error));
    }
    ScopedLocal sddl(raw_sddl);
    const auto encoded = utf8_from_wide(raw_sddl);
    if (!encoded || encoded->empty()) {
        return security_failure(OperationStatus::io_error,
                                "source DACL could not be encoded as UTF-8");
    }
    if (preserve && (!validate_preserved_trash_security(*encoded, detail) ||
        (preserve_permissions && !can_restore_smb_inheritance(path.parent_path(), *encoded, directory, detail)))) {
        return security_failure(OperationStatus::unsupported, std::move(detail));
    }
    if (preserve) {
        FILE_STANDARD_INFO standard{};
        if (!GetFileInformationByHandleEx(handle->get(), FileStandardInfo, &standard, sizeof(standard)) ||
            (!directory && standard.NumberOfLinks != 1) || standard.DeletePending) {
            return security_failure(OperationStatus::unsupported,
                                    "preserved Trash accepts only ordinary single-link files");
        }
    }
    auto snapshot = snapshot_from_handle(handle->get(), detail, directory);
    if (!snapshot) return security_failure(OperationStatus::unknown_outcome, std::move(detail));
    auto result = security_success(std::move(*snapshot), *encoded);
    result.payload_policy = preserve ? TrashPayloadPolicy::preserve_permissions
                                     : TrashPayloadPolicy::strict;
    return result;
}

bool validate_preserved_trash_security(const std::string &sddl_utf8, std::string &detail) {
    if (sddl_utf8.empty() || sddl_utf8.size() > kMaximumTrashSecurityBaselineBytes ||
        sddl_utf8.find('\0') != std::string::npos) {
        detail = "preserved Trash security baseline is empty or exceeds its limit";
        return false;
    }
    const auto text = wide_from_utf8(sddl_utf8);
    PSECURITY_DESCRIPTOR raw{};
    if (!text || !ConvertStringSecurityDescriptorToSecurityDescriptorW(
                     text->c_str(), SDDL_REVISION_1, &raw, nullptr)) {
        detail = "preserved Trash security baseline is invalid";
        return false;
    }
    ScopedLocal descriptor(raw);
    PSID owner{}, group{};
    PACL dacl{};
    BOOL defaulted{}, present{};
    if (!GetSecurityDescriptorOwner(raw, &owner, &defaulted) || !owner || !IsValidSid(owner) ||
        !GetSecurityDescriptorGroup(raw, &group, &defaulted) || !group || !IsValidSid(group) ||
        !GetSecurityDescriptorDacl(raw, &present, &dacl, &defaulted) || !present ||
        !dacl || !IsValidAcl(dacl)) {
        detail = "preserved Trash baseline requires owner, group and non-NULL DACL";
        return false;
    }
    return true;
}

bool can_restore_smb_inheritance(const std::filesystem::path &parent, const std::string &baseline,
                                 bool directory, std::string &detail) {
    ScopedLocal from(physical_parent_security(parent)), to(decode_descriptor(baseline));
    if (from.get() && to.get() && inheritance_reproduces(from.get(), to.get(), directory)) return true;
    detail = "this destination cannot reproduce the saved Trash DACL by inheritance; "
             "choose the original folder or a folder with identical inheritable grants";
    return false;
}

bool can_restore_smb_child_inheritance(const std::string &parent, const std::string &baseline,
                                       bool directory, std::string &detail) {
    ScopedLocal from(decode_descriptor(parent)), to(decode_descriptor(baseline));
    if (from.get() && to.get() && inheritance_reproduces(from.get(), to.get(), directory)) return true;
    detail = "the recorded directory cannot reproduce its child's saved Trash DACL";
    return false;
}

bool verify_preserved_trash_security_handle(void *handle, const std::string &sddl_utf8,
                                           std::string &detail, const std::wstring &private_sid,
                                           const std::filesystem::path &private_parent) {
    if (!validate_preserved_trash_security(sddl_utf8, detail)) return false;
    const auto text = wide_from_utf8(sddl_utf8);
    PSECURITY_DESCRIPTOR expected{};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            text->c_str(), SDDL_REVISION_1, &expected, nullptr)) return false;
    ScopedLocal expected_scope(expected);
    PSECURITY_DESCRIPTOR actual{};
    const auto error = GetSecurityInfo(handle, SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
        nullptr, nullptr, nullptr, nullptr, &actual);
    if (error != ERROR_SUCCESS) {
        detail = windows_error_detail("preserved Trash security could not be read", error);
        return false;
    }
    ScopedLocal actual_scope(actual);
    PSID expected_owner{}, actual_owner{}, expected_group{}, actual_group{};
    PACL expected_dacl{}, actual_dacl{};
    BOOL defaulted{}, present{};
    SECURITY_DESCRIPTOR_CONTROL expected_control{}, actual_control{};
    DWORD revision{};
    const auto read = [&](PSECURITY_DESCRIPTOR sd, PSID &owner, PSID &group, PACL &dacl,
                          SECURITY_DESCRIPTOR_CONTROL &control) {
        return GetSecurityDescriptorOwner(sd, &owner, &defaulted) && owner && IsValidSid(owner) &&
               GetSecurityDescriptorGroup(sd, &group, &defaulted) && group && IsValidSid(group) &&
               GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted) && present && dacl &&
               IsValidAcl(dacl) && GetSecurityDescriptorControl(sd, &control, &revision);
    };
    if (!read(expected, expected_owner, expected_group, expected_dacl, expected_control) ||
        !read(actual, actual_owner, actual_group, actual_dacl, actual_control) ||
        !EqualSid(expected_owner, actual_owner) || !EqualSid(expected_group, actual_group) ||
        expected_control != actual_control) {
        detail = "Trash payload owner, group, control or DACL differs from its preserved baseline";
        return false;
    }
    const bool exact = !private_sid.empty() ||
                       platform::windows_detail::direct_unc(private_parent.native()).has_value() ||
                       platform::windows_detail::verified_smb_handle(handle);
    if (exact ? same_acl(actual_dacl, expected_dacl) : same_preserved_file_acl(handle, actual_dacl, expected_dacl))
        return true;
    FILE_ATTRIBUTE_TAG_INFO attrs{};
    if (private_sid.empty() || private_parent.empty() || (actual_control & SE_DACL_PROTECTED)) {
        detail = "Trash DACL differs from the original baseline; private inheritance is not applicable here";
        return false;
    }
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &attrs, sizeof(attrs)) ||
        (attrs.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        detail = "Trash inheritance could not be verified on a physical object";
        return false;
    }
    const bool directory = (attrs.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const auto *ace = actual_dacl->AceCount == 1 ? simple_ace(actual_dacl, 0) : nullptr;
    PSID sid{};
    if (!ace || ace->Mask != FILE_ALL_ACCESS || !inherited_only(actual_dacl, directory) ||
        !inherited_only(expected_dacl, directory)) {
        detail = "Trash DACL changed: expected simple inherited grants and one inherited private full-access ACE";
        return false;
    }
    if (!ConvertStringSidToSidW(private_sid.c_str(), &sid)) {
        detail = "Trash private inheritance cannot be bound to the verified server SID";
        return false;
    }
    ScopedLocal sid_owner(sid);
    if (!EqualSid(sid, const_cast<DWORD *>(&ace->SidStart))) {
        detail = "Trash private ACE names a different server principal";
        return false;
    }
    ScopedLocal parent(physical_parent_security(private_parent));
    if (!parent.get()) {
        detail = "Trash immediate parent DACL could not be read for the inheritance check";
        return false;
    }
    if (inheritance_reproduces(parent.get(), actual, directory)) return true;
    detail = "Trash immediate parent grants do not reproduce the observed private DACL";
    return false;
}

TrashSecurityResult verify_preserved_trash_payload(const std::filesystem::path &path,
    const SourceSnapshot &expected, const std::string &sddl_utf8, const bool allow_revision_advance,
    const bool directory, const std::wstring &private_sid) {
    std::string detail;
    auto handle = open_verified_file(path, expected, READ_CONTROL, detail, allow_revision_advance, directory);
    if (!handle) return security_failure(OperationStatus::conflict, std::move(detail));
    FILE_STANDARD_INFO standard{};
    if (!GetFileInformationByHandleEx(handle->get(), FileStandardInfo, &standard, sizeof(standard)) ||
        (!directory && standard.NumberOfLinks != 1) || standard.DeletePending ||
        !verify_preserved_trash_security_handle(handle->get(), sddl_utf8, detail, private_sid, path.parent_path())) {
        return security_failure(OperationStatus::permission_denied,
            detail.empty() ? "preserved Trash payload is not an ordinary single-link file" : std::move(detail));
    }
    auto snapshot = snapshot_from_handle(handle->get(), detail, directory);
    if (snapshot && (snapshot->size_bytes != expected.size_bytes ||
                     ((!directory || !allow_revision_advance) &&
                      snapshot->modified_unix_ns != expected.modified_unix_ns))) {
        return security_failure(OperationStatus::source_changed,
                                "preserved Trash payload content metadata changed");
    }
    return snapshot ? security_success(std::move(*snapshot))
                    : security_failure(OperationStatus::unknown_outcome, std::move(detail));
}

TrashSecurityResult harden_trash_payload(const std::filesystem::path &path,
                                         const SourceSnapshot &expected, const bool directory,
                                         const bool allow_revision_advance) {
    std::string detail;
    const auto user = current_user_sid(detail);
    if (!user) {
        return security_failure(OperationStatus::io_error, std::move(detail));
    }
    return apply_dacl(path, expected, L"D:P(A;;FA;;;SY)(A;;FA;;;" + user->text + L")", directory,
                      allow_revision_advance);
}

TrashSecurityResult restore_trash_security(const std::filesystem::path &path,
                                           const SourceSnapshot &expected,
                                           const std::string &original_sddl_utf8,
                                           const bool directory,
                                           const bool allow_revision_advance) {
    const auto sddl = wide_from_utf8(original_sddl_utf8);
    if (!sddl) {
        return security_failure(OperationStatus::invalid_request,
                                "stored source DACL is not valid UTF-8");
    }
    return apply_dacl(path, expected, *sddl, directory, allow_revision_advance);
}

TrashSecurityResult verify_hardened_trash_payload(const std::filesystem::path &path,
                                                  const SourceSnapshot &expected,
                                                  const bool allow_revision_advance,
                                                  const bool directory) {
    std::string detail;
    auto handle =
        open_verified_file(path, expected, READ_CONTROL, detail, allow_revision_advance, directory);
    if (!handle) {
        return security_failure(OperationStatus::conflict, std::move(detail));
    }
    const auto user = current_user_sid(detail);
    if (!user ||
        !verify_exact_owned_dacl(handle->get(), L"D:P(A;;FA;;;SY)(A;;FA;;;" + user->text + L")",
                                 user->text, detail)) {
        return security_failure(OperationStatus::permission_denied, std::move(detail));
    }
    auto snapshot = snapshot_from_handle(handle->get(), detail, directory);
    return snapshot ? security_success(std::move(*snapshot))
                    : security_failure(OperationStatus::unknown_outcome, std::move(detail));
}

TrashSecurityResult verify_restored_trash_payload(const std::filesystem::path &path,
                                                  const SourceSnapshot &expected,
                                                  const std::string &original_sddl_utf8,
                                                  const bool allow_revision_advance,
                                                  const bool directory) {
    const auto sddl = wide_from_utf8(original_sddl_utf8);
    if (!sddl) {
        return security_failure(OperationStatus::invalid_request,
                                "stored source DACL is not valid UTF-8");
    }
    std::string detail;
    auto handle =
        open_verified_file(path, expected, READ_CONTROL, detail, allow_revision_advance, directory);
    if (!handle) {
        return security_failure(OperationStatus::conflict, std::move(detail));
    }
    const auto user = current_user_sid(detail);
    if (!user || !verify_exact_owned_dacl(handle->get(), *sddl, user->text, detail)) {
        return security_failure(OperationStatus::permission_denied, std::move(detail));
    }
    auto snapshot = snapshot_from_handle(handle->get(), detail, directory);
    return snapshot ? security_success(std::move(*snapshot))
                    : security_failure(OperationStatus::unknown_outcome, std::move(detail));
}

bool validate_restorable_trash_dacl(const std::string &sddl_utf8, std::string &detail_utf8) {
    const auto sddl = wide_from_utf8(sddl_utf8);
    if (!sddl) {
        detail_utf8 = "stored source DACL is not valid UTF-8";
        return false;
    }
    PSECURITY_DESCRIPTOR raw_descriptor{};
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl->c_str(), SDDL_REVISION_1,
                                                             &raw_descriptor, nullptr) == FALSE) {
        detail_utf8 = windows_error_detail("stored source DACL is invalid", GetLastError());
        return false;
    }
    ScopedLocal descriptor(raw_descriptor);
    BOOL present{};
    BOOL defaulted{};
    PACL dacl{};
    if (GetSecurityDescriptorDacl(raw_descriptor, &present, &dacl, &defaulted) == FALSE ||
        present == FALSE || dacl == nullptr || IsValidAcl(dacl) == FALSE) {
        detail_utf8 = "stored source DACL is not restorable";
        return false;
    }
    return true;
}

bool current_user_sid_text(std::wstring &sid, std::string &detail_utf8) {
    const auto user = current_user_sid(detail_utf8);
    if (!user) {
        return false;
    }
    sid = user->text;
    return true;
}

#if defined(VOVE_TRASH_COORDINATOR_TEST_HOOKS)
void fail_next_trash_capture_open_for_test(const DWORD error) noexcept {
    next_capture_open_error = error;
}

void set_trash_directory_create_hook(const TrashDirectoryCreateHook hook) noexcept {
    directory_create_hook.store(hook, std::memory_order_release);
}
void set_legacy_trash_owner_observation_hook(const LegacyTrashOwnerObservationHook hook) noexcept {
    legacy_owner_observation_hook.store(hook, std::memory_order_release);
}
#endif

static std::wstring private_directory_policy(const std::wstring &sid_text, bool smb) {
    return L"O:" + sid_text + (smb ? L"D:P" : L"D:P(A;OICI;FA;;;SY)") +
           L"(A;OICI;FA;;;" + sid_text + L")";
}

bool verify_server_trash_acl(void *handle, const std::wstring &server_sid, std::string &detail) {
    return verify_exact_owned_dacl(handle, private_directory_policy(server_sid, true), server_sid,
                                   detail, false, true);
}

static bool create_private_directory(const std::filesystem::path &vault, const std::wstring &sid_text,
                                     std::string &detail_utf8, bool smb) {
    // TokenOwner can be a group; new private directories must belong to TokenUser explicitly.
    const auto descriptor_text = private_directory_policy(sid_text, smb);
    PSECURITY_DESCRIPTOR raw_descriptor{};
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            descriptor_text.c_str(), SDDL_REVISION_1, &raw_descriptor, nullptr) == FALSE) {
        detail_utf8 =
            windows_error_detail("trash vault security descriptor is invalid", GetLastError());
        return false;
    }
    ScopedLocal descriptor(raw_descriptor);
    SECURITY_ATTRIBUTES attributes{.nLength = sizeof(SECURITY_ATTRIBUTES),
                                   .lpSecurityDescriptor = raw_descriptor,
                                   .bInheritHandle = FALSE};
#if defined(VOVE_TRASH_COORDINATOR_TEST_HOOKS)
    if (const auto hook = directory_create_hook.load(std::memory_order_acquire)) {
        hook(vault, attributes.lpSecurityDescriptor);
    }
#endif
    const auto created = CreateDirectoryW(vault.c_str(), &attributes);
    const auto create_error = created != FALSE ? ERROR_SUCCESS : GetLastError();
    if (created == FALSE && create_error != ERROR_ALREADY_EXISTS) {
        detail_utf8 =
            windows_error_detail("per-user trash vault could not be created", create_error);
        return false;
    }
    // The descriptor is applied at creation. Existing or concurrently created directories are read-only.
    return smb ? pin_smb_trash_directory(vault, sid_text, detail_utf8).valid()
               : pin_owned_trash_directory(vault, sid_text, detail_utf8).valid();
}

bool secure_owned_trash_vault(const std::filesystem::path &vault, const std::wstring &sid,
                              std::string &detail) {
    return create_private_directory(vault, sid, detail, false);
}

bool secure_smb_trash_directory(const std::filesystem::path &directory, const std::wstring &sid,
                                std::string &detail) {
    if (!platform::windows_detail::direct_unc(directory.native())) {
        detail = "SMB Trash needs a canonical UNC directory";
        return false;
    }
    return create_private_directory(directory, sid, detail, true);
}

bool verify_owned_trash_vault(const std::filesystem::path &vault, const std::wstring &sid_text,
                              std::string &detail_utf8) {
    return pin_owned_trash_directory(vault, sid_text, detail_utf8).valid();
}

bool repair_empty_legacy_trash_vault(const std::filesystem::path &vault,
                                     const std::filesystem::path &canonical_vault,
                                     const std::wstring &sid_text, const std::stop_token &stop,
                                     std::string &detail_utf8) {
    if (stop.stop_requested()) {
        detail_utf8 = "legacy Trash owner repair cancelled";
        return false;
    }
    ScopedHandle handle(CreateFileW(vault.c_str(), READ_CONTROL | WRITE_OWNER |
                                      FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                                    FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                    nullptr));
    if (!handle.valid()) {
        detail_utf8 = windows_error_detail("legacy Trash vault could not be opened", GetLastError());
        return false;
    }
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (GetFileInformationByHandleEx(handle.get(), FileAttributeTagInfo, &attributes,
                                     sizeof(attributes)) == FALSE ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        detail_utf8 = "legacy Trash vault is not a physical directory";
        return false;
    }
    std::array<wchar_t, 32'768> resolved{};
    const auto length = GetFinalPathNameByHandleW(handle.get(), resolved.data(),
                                                 static_cast<DWORD>(resolved.size()), VOLUME_NAME_GUID);
    const auto expected = canonical_vault.lexically_normal().make_preferred();
    if (length == 0 || length >= resolved.size() ||
        _wcsicmp(resolved.data(), expected.c_str()) != 0) {
        detail_utf8 = "legacy Trash vault resolved outside its expected physical path";
        return false;
    }
    std::array<wchar_t, 32'768> volume{};
    std::array<wchar_t, 32> filesystem{};
    if (GetVolumePathNameW(resolved.data(), volume.data(), static_cast<DWORD>(volume.size())) == FALSE ||
        GetDriveTypeW(volume.data()) != DRIVE_FIXED ||
        GetVolumeInformationByHandleW(handle.get(), nullptr, 0, nullptr, nullptr, nullptr,
                                        filesystem.data(), static_cast<DWORD>(filesystem.size())) == FALSE ||
        _wcsicmp(filesystem.data(), L"NTFS") != 0) {
        detail_utf8 = "legacy Trash owner repair requires a local fixed NTFS volume";
        return false;
    }
    const auto policy = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;" + sid_text + L")";
    if (!verify_exact_owned_dacl(handle.get(), policy, sid_text, detail_utf8, true)) {
        return false;
    }
    alignas(FILE_STREAM_INFO) std::array<std::byte, 1024> streams{};
    SetLastError(ERROR_SUCCESS);
    const auto stream_result = GetFileInformationByHandleEx(
        handle.get(), FileStreamInfo, streams.data(), static_cast<DWORD>(streams.size()));
    const auto stream_error = GetLastError();
    if (stream_result != FALSE || stream_error != ERROR_HANDLE_EOF) {
        detail_utf8 = windows_error_detail(
            "legacy Trash vault has data streams or their absence could not be verified",
            stream_result != FALSE ? ERROR_NOT_SUPPORTED : stream_error);
        return false;
    }
    alignas(FILE_ID_BOTH_DIR_INFO) std::array<std::byte, 4096> entries{};
    bool empty{};
    for (unsigned page = 0; page < 4; ++page) {
        if (GetFileInformationByHandleEx(handle.get(), page == 0 ? FileIdBothDirectoryRestartInfo
                                                                : FileIdBothDirectoryInfo,
                                          entries.data(), static_cast<DWORD>(entries.size())) == FALSE) {
            const auto error = GetLastError();
            if (error == ERROR_NO_MORE_FILES) {
                empty = true;
                break;
            }
            detail_utf8 = windows_error_detail("legacy Trash vault could not be enumerated", error);
            return false;
        }
        std::size_t offset{};
        for (;;) {
            if (offset + offsetof(FILE_ID_BOTH_DIR_INFO, FileName) > entries.size()) {
                detail_utf8 = "legacy Trash vault returned invalid directory entries";
                return false;
            }
            const auto *entry = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO *>(entries.data() + offset);
            const auto bytes = static_cast<std::size_t>(entry->FileNameLength);
            if (bytes % sizeof(wchar_t) != 0 ||
                bytes > entries.size() - offset - offsetof(FILE_ID_BOTH_DIR_INFO, FileName)) {
                detail_utf8 = "legacy Trash vault returned an invalid entry name";
                return false;
            }
            const std::wstring_view name(entry->FileName, bytes / sizeof(wchar_t));
            if (name != L"." && name != L"..") {
                detail_utf8 = "legacy Trash vault is not empty; owner was not changed";
                return false;
            }
            if (entry->NextEntryOffset == 0) break;
            if (entry->NextEntryOffset < offsetof(FILE_ID_BOTH_DIR_INFO, FileName) ||
                entry->NextEntryOffset % alignof(FILE_ID_BOTH_DIR_INFO) != 0 ||
                entry->NextEntryOffset > entries.size() - offset) {
                detail_utf8 = "legacy Trash vault returned an invalid entry offset";
                return false;
            }
            offset += entry->NextEntryOffset;
        }
    }
    if (!empty || stop.stop_requested()) {
        detail_utf8 = "legacy Trash owner repair cancelled or emptiness could not be verified";
        return false;
    }
    const auto user = current_user_sid(detail_utf8);
    if (!user) return false;
    // Only the vault owner changes. Concurrent child/stream creation cannot cause data deletion.
    const auto changed = SetSecurityInfo(handle.get(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
                                         user->sid, nullptr, nullptr, nullptr);
    if (changed != ERROR_SUCCESS) {
        detail_utf8 = windows_error_detail("legacy Trash vault owner could not be corrected", changed);
        return false;
    }
    if (!verify_exact_owned_dacl(handle.get(), policy, sid_text, detail_utf8)) {
        detail_utf8 = "legacy Trash owner updated, but verification failed: " + detail_utf8;
        return false;
    }
    detail_utf8.clear();
    return true;
}

TrashDirectoryLease pin_private_directory(const std::filesystem::path &directory,
                                          const std::wstring &sid_text, std::string &detail_utf8,
                                          bool *missing, bool smb) {
    if (missing != nullptr) {
        *missing = false;
    }
    ScopedHandle handle(
        CreateFileW(directory.c_str(), READ_CONTROL | FILE_LIST_DIRECTORY | SYNCHRONIZE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!handle.valid()) {
        const auto error = GetLastError();
        if (missing != nullptr &&
            (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)) {
            *missing = true;
        }
        detail_utf8 = windows_error_detail("owned trash directory could not be pinned", error);
        return {};
    }
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (GetFileInformationByHandleEx(handle.get(), FileAttributeTagInfo, &attributes,
                                     sizeof(attributes)) == FALSE ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        detail_utf8 = "owned trash directory is not a physical directory";
        return {};
    }
    if (smb && !platform::windows_detail::verified_smb_handle(handle.get())) {
        detail_utf8 = "server Trash directory is not on a verified SMB connection";
        return {};
    }
    if (!(smb ? verify_server_trash_acl(handle.get(), sid_text, detail_utf8)
              : verify_exact_owned_dacl(handle.get(), private_directory_policy(sid_text, false),
                                        sid_text, detail_utf8))) {
        return {};
    }
    return TrashDirectoryLease(handle.release());
}

TrashDirectoryLease pin_owned_trash_directory(const std::filesystem::path &directory,
                                              const std::wstring &sid, std::string &detail, bool *missing) {
    return pin_private_directory(directory, sid, detail, missing, false);
}

TrashDirectoryLease pin_smb_trash_directory(const std::filesystem::path &directory,
                                            const std::wstring &sid, std::string &detail, bool *missing) {
    return pin_private_directory(directory, sid, detail, missing, true);
}

bool remove_empty_trash_container_handle_bound(const std::filesystem::path &container,
                                               const bool tolerate_not_empty,
                                               std::string &detail_utf8) {
    ScopedHandle handle(
        CreateFileW(container.c_str(), DELETE | FILE_LIST_DIRECTORY | SYNCHRONIZE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!handle.valid()) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            return true;
        }
        detail_utf8 = windows_error_detail("trash container could not be opened", error);
        return false;
    }
    FILE_ATTRIBUTE_TAG_INFO attributes{};
    if (GetFileInformationByHandleEx(handle.get(), FileAttributeTagInfo, &attributes,
                                     sizeof(attributes)) == FALSE ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        detail_utf8 = "trash container retirement rejected a non-physical directory";
        return false;
    }
    // Both operations request ordinary delete-on-close on this verified handle.
    // SMB servers need not implement the extended information class.
    const bool remote = platform::windows_detail::verified_smb_handle(handle.get());
    FILE_DISPOSITION_INFO basic{TRUE};
    FILE_DISPOSITION_INFO_EX extended{.Flags = static_cast<DWORD>(FILE_DISPOSITION_FLAG_DELETE)};
    const BOOL marked = remote
        ? SetFileInformationByHandle(handle.get(), FileDispositionInfo, &basic, sizeof(basic))
        : SetFileInformationByHandle(handle.get(), FileDispositionInfoEx, &extended, sizeof(extended));
    if (!marked) {
        const auto error = GetLastError();
        if (tolerate_not_empty && error == ERROR_DIR_NOT_EMPTY) {
            return true;
        }
        detail_utf8 = windows_error_detail("trash container could not be retired", error);
        return false;
    }
    if (remote) {
        if (!CloseHandle(handle.release())) {
            detail_utf8 = windows_error_detail("SMB Trash container close was not confirmed", GetLastError());
            return false;
        }
        if (GetFileAttributesW(container.c_str()) != INVALID_FILE_ATTRIBUTES) {
            detail_utf8 = "SMB Trash container path is still occupied after removal";
            return false;
        }
        const auto error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            detail_utf8 = windows_error_detail("SMB Trash container removal could not be confirmed", error);
            return false;
        }
    }
    return true;
}

} // namespace vove::fileops::detail
