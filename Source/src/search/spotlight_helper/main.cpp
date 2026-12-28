#include "../search_protocol.hpp"
#include "../../platform/posix/cf_ref.hpp"
#include "../../platform/posix/macos_parent.hpp"
#include "vove/core/catalog_visibility.hpp"
#include "vove/core/directory_model.hpp"
#include "vove/search/global_search.hpp"

#include <CoreServices/CoreServices.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_set>

namespace {
using namespace vove;
using platform::CFRef;

CFRef<CFStringRef> cf_string(const std::string &text) {
    return CFRef<CFStringRef>(CFStringCreateWithBytes(nullptr,
        reinterpret_cast<const UInt8 *>(text.data()), static_cast<CFIndex>(text.size()),
        kCFStringEncodingUTF8, false));
}

std::string utf8(CFTypeRef value) {
    if (!value || CFGetTypeID(value) != CFStringGetTypeID()) return {};
    CFRef<CFMutableStringRef> text(CFStringCreateMutableCopy(
        nullptr, 0, static_cast<CFStringRef>(value)));
    if (!text) return {};
    CFStringNormalize(text.get(), kCFStringNormalizationFormC);
    const auto size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(text.get()),
                                                        kCFStringEncodingUTF8);
    if (size <= 0 || size > 65536) return {};
    std::string result(static_cast<std::size_t>(size) + 1U, '\0');
    if (!CFStringGetCString(text.get(), result.data(), size + 1, kCFStringEncodingUTF8)) return {};
    result.resize(result.find('\0'));
    return result;
}

// Scope is a separate array, not part of the predicate. Recheck both the paths
// and the literal name after Spotlight's case-insensitive candidate selection.
CFRef<MDQueryRef> query_index(CFArrayRef roots, std::string_view text, CFIndex maximum) {
    std::string expression = "kMDItemFSName == \"*";
    for (const auto c : text) {
        if (c == '\\' || c == '"' || c == '*' || c == '?') expression += '\\';
        expression += c;
    }
    if (!text.empty()) expression += '*';
    expression += "\"cd";
    auto predicate = cf_string(expression);
    if (!predicate) return {};
    CFRef<MDQueryRef> query(MDQueryCreate(nullptr, predicate.get(), nullptr, nullptr));
    if (!query) return {};
    MDQuerySetSearchScope(query.get(), roots, 0);
    MDQuerySetMaxCount(query.get(), maximum);
    if (!MDQueryExecute(query.get(), kMDQuerySynchronous)) return {};
    return query;
}

bool send(const search::SearchBatch &batch) {
    return search::protocol::write_stream_frame(
        std::cout, search::protocol::encode_batch_payload(batch));
}

int run(search::SearchRequest &request) {
    search::SearchBatch batch;
    batch.generation = request.generation;
    const auto finish = [&](search::SearchStatus status, const std::string &message = {}) {
        batch.is_final = true;
        batch.status = status;
        batch.message_utf8 = message;
        return send(batch) ? 0 : 4;
    };
    for (auto &root : request.allowed_roots_utf8) root = utf8(cf_string(root).get());
    const search::AllowedRootFilter allowed(request.allowed_roots_utf8);
    const auto &roots = allowed.normalized_roots();
    const auto needle = utf8(cf_string(request.query_utf8).get());
    if (roots.empty() || needle.empty() || request.maximum_results == 0 ||
        request.maximum_results > search::kMaximumSearchResults) {
        return finish(search::SearchStatus::invalid_request, "missing or invalid search scope");
    }
    CFRef<CFMutableArrayRef> scope(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
    if (!scope) return finish(search::SearchStatus::provider_unavailable);
    for (const auto &root : roots) {
        auto value = cf_string(root);
        if (!value) return finish(search::SearchStatus::invalid_request);
        CFArrayAppendValue(scope.get(), value.get());
    }
    const auto limit = static_cast<CFIndex>(std::min<std::size_t>(
        search::kMaximumSearchResults + 1, std::max<std::size_t>(4096, request.maximum_results * 8 + 1)));
    auto query = query_index(scope.get(), needle, limit);
    if (!query) return finish(search::SearchStatus::provider_unavailable);
    const auto count = MDQueryGetResultCount(query.get());
    if (!count) {
        auto probe = query_index(scope.get(), {}, 1);
        if (!probe) return finish(search::SearchStatus::provider_unavailable);
        if (!MDQueryGetResultCount(probe.get())) {
            return finish(search::SearchStatus::scope_not_indexed,
                          roots.size() == 1 ? roots.front() : std::string{});
        }
    }
    const auto folded = core::make_search_key(needle);
    const void *keys[]{kMDItemContentType, kMDItemFSSize, kMDItemFSContentChangeDate};
    const CFRef<CFArrayRef> fields(CFArrayCreate(nullptr, keys, 3, &kCFTypeArrayCallBacks));
    if (!fields) return finish(search::SearchStatus::provider_unavailable);
    std::unordered_set<std::string> seen;
    batch.truncated = count >= limit;
    for (CFIndex i = 0; i < count; ++i) {
        auto item = static_cast<MDItemRef>(const_cast<void *>(MDQueryGetResultAtIndex(query.get(), i)));
        if (!item) continue;
        // On Sequoia the dictionary can contain the physical /System/Volumes/Data
        // path, while a single kMDItemPath read returns the user's logical path.
        const CFRef<CFTypeRef> item_path(MDItemCopyAttribute(item, kMDItemPath));
        auto path = utf8(item_path.get());
        if (path.empty() || !allowed.contains(path) || core::has_service_catalog_ancestor(path) ||
            seen.contains(path)) continue;
        core::DirectoryEntry entry;
        entry.path_utf8 = path;
        entry.name_utf8 = std::filesystem::path(path).filename().string();
        entry.search_key_utf8 = core::make_search_key(entry.name_utf8);
        if (entry.search_key_utf8.find(folded) == std::string::npos) continue;
        const CFRef<CFDictionaryRef> info(MDItemCopyAttributes(item, fields.get()));
        if (!info) continue;
        const auto attribute = [&](CFStringRef key) {
            return CFDictionaryGetValue(info.get(), key);
        };
        const auto type = utf8(attribute(kMDItemContentType));
        if (type == "public.symlink" || type == "com.apple.alias-file") continue;
        if (type == "public.folder" || type == "public.directory") {
            entry.kind = core::EntryKind::directory;
        }
        if (!core::visible_in_search_results(entry)) continue;
        if (batch.total_matches >= request.maximum_results) {
            batch.truncated = true;
            break;
        }
        seen.insert(std::move(path));
        entry.id = ++batch.total_matches;
        entry.state = core::EntryState::metadata_ready;
        auto size = static_cast<CFNumberRef>(attribute(kMDItemFSSize));
        std::int64_t bytes{};
        if (size && CFGetTypeID(size) == CFNumberGetTypeID() &&
            CFNumberGetValue(size, kCFNumberSInt64Type, &bytes) && bytes > 0) {
            entry.size_bytes = static_cast<std::uint64_t>(bytes);
        }
        auto date = static_cast<CFDateRef>(attribute(kMDItemFSContentChangeDate));
        if (date && CFGetTypeID(date) == CFDateGetTypeID()) {
            const auto time = CFDateGetAbsoluteTime(date) + kCFAbsoluteTimeIntervalSince1970;
            if (std::abs(time) < 9.22e9) entry.modified_unix_ns = std::llround(time * 1e9);
        }
        batch.entries.push_back(std::move(entry));
        if (batch.entries.size() == search::kSearchBatchSize) {
            if (!send(batch)) return 4;
            batch.entries.clear();
        }
    }
    return finish(search::SearchStatus::success);
}
} // namespace

int main() {
    try {
        if (!vove::platform::watch_parent()) return 2;
        std::ios::sync_with_stdio(false);
        std::vector<std::byte> payload;
        std::string error;
        vove::search::SearchRequest request;
        if (!vove::search::protocol::read_stream_frame(std::cin, payload, error) ||
            !vove::search::protocol::decode_request_payload(payload, request, error)) return 2;
        return run(request);
    } catch (...) {
        return 5;
    }
}
