#pragma once

#include "vove/core/reserved_names.hpp"
#include "vove/fileops/basic_directory_transfer.hpp"

namespace vove::fileops::detail {

// Catalog visibility is not an ownership test. Hidden documents and cache
// files are ordinary entries. No path *inside* a reserved directory is payload.
enum class TreePath { ordinary, vault, operation_container, reserved };

[[nodiscard]] inline TreePath classify_tree_path(const std::filesystem::path &path) {
    for (auto part = path.begin(); part != path.end(); ++part) {
        const auto name = part->u8string();
        if (!core::is_internal_filename(name)) continue;
        if (++part != path.end()) return TreePath::reserved;
        if (core::is_trash_vault_name(name)) return TreePath::vault;
        if (core::is_trash_storage_name(name)) return TreePath::operation_container;
        return TreePath::reserved;
    }
    return TreePath::ordinary;
}

[[nodiscard]] inline bool valid_tree_entry(const BasicDirectoryTransferEntry &entry,
                                           const bool allow_vault) {
    const auto path = classify_tree_path(entry.relative_path);
    return path == TreePath::ordinary ||
           (allow_vault && path == TreePath::vault &&
            entry.kind == BasicDirectoryTransferEntryKind::directory);
}

// The source manifest protects the empty leaf until retirement. A staged
// copy must not create a new vault with inherited permissions on another volume.
[[nodiscard]] inline bool source_only_vault(const BasicDirectoryTransferEntry &entry) {
    return entry.kind == BasicDirectoryTransferEntryKind::directory &&
           core::is_trash_vault_name(entry.relative_path.filename().u8string());
}

} // namespace vove::fileops::detail
