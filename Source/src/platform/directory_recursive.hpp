#pragma once

#include "directory_enumerator.hpp"
#include "vove/core/catalog_visibility.hpp"

#include <chrono>
#include <utility>
#include <vector>

namespace vove::platform::detail {

// Apply before opening children, including TMP-named directories (subtree pruning).
[[nodiscard]] inline bool recursive_name_excluded(const std::string_view name) noexcept {
    return name.empty() || name.front() == '.' || core::catalog_name_has_suffix(name, ".tmp");
}

[[nodiscard]] inline std::size_t recursive_metadata_cost(const core::DirectoryEntry &entry) {
    // Include decoder search keys, string capacity slack, and model bookkeeping.
    return sizeof(entry) + 256U +
           2U * (entry.name_utf8.size() + entry.path_utf8.size() + entry.source_revision_utf8.size());
}

class RecursiveTraversal {
  public:
    RecursiveTraversal(const catalog::CatalogRequest &request, const EntryCallback &on_entry,
                       const ProgressCallback &on_progress)
        : request(request), on_entry_(on_entry), on_progress_(on_progress),
          deadline_(std::chrono::steady_clock::now() + request.total_timeout) {}

    [[nodiscard]] bool tick() {
        if (stopped_) {
            return false;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline_) {
            result.error = {.kind = catalog::CatalogErrorKind::timed_out,
                            .message_utf8 = "Recursive catalog total time limit reached"};
            result.truncated = true;
            stopped_ = true;
            return false;
        }
        if (on_progress_ && now >= next_progress_) {
            next_progress_ = now + catalog::kRecursiveCatalogProgressInterval;
            if (!on_progress_(result.directories_visited)) {
                result.error = {.kind = catalog::CatalogErrorKind::cancelled, .message_utf8 = {}};
                result.truncated = true;
                stopped_ = true;
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool enter(const std::uint32_t depth) {
        if (!tick()) {
            return false;
        }
        if (depth > request.maximum_depth) {
            result.truncated = true;
            return false;
        }
        if (result.directories_visited >= request.maximum_directories) {
            result.truncated = true;
            stopped_ = true;
            return false;
        }
        ++result.directories_visited;
        return true;
    }

    void skip(catalog::CatalogError error = {}, const bool root = false) {
        result.truncated = true;
        if (request.mosaic_sample && error) {
            // A partial sample cannot establish authority over the assembled image.
            stopped_ = true;
        }
        if (!result.error || root) {
            result.error = std::move(error);
        }
        result.root_failed = result.root_failed || root;
    }

    // Count directory records before any per-file metadata requests. One large branch
    // must not exhaust the entire budget before its siblings get a turn.
    [[nodiscard]] bool sample_record(std::uint32_t depth, std::size_t &local_count) {
        if (!request.mosaic_sample) return true;
        if (records_ >= request.maximum_entries) {
            result.truncated = stopped_ = true;
            return false;
        }
        // Reserve six records for each of the eight possible subdirectories.
        if (local_count >= (depth ? 6U : 16U)) {
            result.truncated = true;
            return false;
        }
        ++records_;
        ++local_count;
        return true;
    }

    [[nodiscard]] bool emit(core::DirectoryEntry entry) {
        if (!tick()) {
            return false;
        }
        const auto cost = recursive_metadata_cost(entry);
        if (entry.path_utf8.size() > catalog::kRecursiveCatalogMaximumPathBytes ||
            files_ >= catalog::recursive_entry_limit(request) ||
            cost > catalog::kRecursiveCatalogMaximumMetadataBytes - metadata_bytes_) {
            result.truncated = true;
            stopped_ = true;
            return false;
        }
        metadata_bytes_ += cost;
        ++files_;
        if (!on_entry_(std::move(entry))) {
            result.error = {.kind = catalog::CatalogErrorKind::cancelled, .message_utf8 = {}};
            result.truncated = true;
            stopped_ = true;
            return false;
        }
        return true;
    }

    const catalog::CatalogRequest &request;
    EnumerationResult result;

  private:
    const EntryCallback &on_entry_;
    const ProgressCallback &on_progress_;
    std::chrono::steady_clock::time_point deadline_;
    std::chrono::steady_clock::time_point next_progress_{};
    std::size_t files_{};
    std::size_t records_{};
    std::size_t metadata_bytes_{};
    bool stopped_{};
};

struct SampleLevel {
    std::vector<std::filesystem::path> names;
    std::size_t files_left{};

    [[nodiscard]] bool accept_file(std::string_view name) {
        if (!files_left || core::mosaic_decode_rank(name) == 2) return false;
        --files_left;
        return true;
    }
};

// Retain the checked parents while sampling their children. Never reopen a collected
// absolute path. At level three visit one child per branch before taking a second.
template <typename Handle, typename Open, typename List>
void sample_folders(RecursiveTraversal &scan, const Handle &root,
                    const std::filesystem::path &path, Open open, List list) {
    struct Branch {
        Handle handle;
        std::filesystem::path path;
        SampleLevel children;
    };
    SampleLevel top;
    list(root, path, 0, top);
    std::vector<Branch> branches;
    for (const auto &name : top.names) {
        if (!scan.enter(1)) return;
        auto handle = open(root, name, path / name);
        if (!handle) continue;
        auto &branch = branches.emplace_back(Branch{std::move(handle), path / name, {}});
        branch.children.files_left = catalog::kMosaicSampleFiles / top.names.size();
        list(branch.handle, branch.path, 1, branch.children);
    }
    std::size_t remaining = catalog::kMosaicBranches;
    for (std::size_t i = 0; i < catalog::kMosaicBranches; ++i) {
        for (auto &branch : branches) {
            auto &children = branch.children;
            if (i >= children.names.size() || !children.files_left) continue;
            if (!remaining || !scan.enter(2)) return;
            --remaining;
            const auto &name = children.names[i];
            const auto child_path = branch.path / name;
            auto handle = open(branch.handle, name, child_path);
            if (!handle) continue;
            const auto siblings = children.names.size() - i;
            const auto share = (children.files_left + siblings - 1) / siblings;
            SampleLevel leaf{{}, share};
            list(handle, child_path, 2, leaf);
            children.files_left -= share - leaf.files_left;
        }
    }
}

} // namespace vove::platform::detail
