#pragma once

#include "trash_security.hpp"
#include "../trash_windows_storage.hpp"

namespace vove::fileops {
bool is_trash_item(const std::filesystem::path &path);
}

namespace vove::fileops::detail {

// Hold every physical parent while observing or mutating names. The payload itself may already
// be absent after a durable intent; absence without this namespace evidence is not a receipt.
class SmbTrashScope {
    SmbParentPins parents_;
    TrashDirectoryLease vault_, container_;

    bool pin_chain(const std::filesystem::path &leaf, const std::string &key,
                   std::string &error) {
        const auto share = trash_unc_share(leaf);
        if (share.empty() || !leaf.has_filename() || leaf == share) {
            error = "SMB Trash needs a canonical item below the recorded share";
            return false;
        }
        // Walk from the share down, never probing above it or enumerating children.
        auto parent = share;
        const auto relative = leaf.parent_path().lexically_relative(share);
        if (relative.empty()) {
            error = "SMB Trash could not establish the parent on the recorded share";
            return false;
        }
        for (const auto &part : relative) {
            if (part != L".") parent /= part;
            auto pin = trash_smb_location(parent, true);
            if (!pin || !pin->directory || pin->key != key) {
                error = "SMB Trash parent is not a physical directory on the recorded share";
                return false;
            }
            parents_.push_back(std::move(pin->handle));
        }
        return true;
    }

  public:
    std::wstring server_sid;
    bool pin(const std::filesystem::path &payload, const std::filesystem::path &other,
             const std::string &key, bool store, std::string &error) {
        if (!pin_chain(payload, key, error) ||
            (!other.empty() && !pin_chain(other, key, error))) return false;
        for (auto item = payload; !item.empty() && item.has_filename(); item = item.parent_path()) {
            if (!is_trash_item(item)) continue;
            const auto container = item.parent_path();
            const auto vault = container.parent_path();
            if (!ordinary_share_parent(vault.parent_path()) || (!other.empty() && item != payload))
                break;
            auto &sid = server_sid;
            if (!smb_trash_user_sid(vault.parent_path(), key, sid, error)) return false;
            if (vault != share_vault(vault.parent_path(), sid)) break;
            if (store && vault.parent_path() != other.parent_path()) {
                error = "SMB Trash vault is not beside the selected item";
                return false;
            }
            if (!other.empty() && (!ordinary_share_parent(other.parent_path()) ||
                !same_trash_path(trash_unc_share(vault), trash_unc_share(other)))) {
                error = "SMB Trash destination must be an ordinary directory on the recorded share";
                return false;
            }
            vault_ = pin_smb_trash_directory(vault, sid, error);
            if (!vault_.valid()) return false;
            container_ = pin_smb_trash_directory(container, sid, error);
            return container_.valid();
        }
        error = "SMB Trash path does not name an item in the recorded per-user vault";
        return false;
    }
};

} // namespace vove::fileops::detail
