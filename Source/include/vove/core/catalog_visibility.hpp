#pragma once

#include "vove/core/directory_entry.hpp"
#include "vove/core/reserved_names.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace vove::core {

// Filename hints only. Catalog-only formats must not expand the nested SMB scan.
enum class PreviewHint { raster, design, catalog_only, other };

[[nodiscard]] inline PreviewHint preview_hint(std::string_view name) noexcept {
    using enum PreviewHint;
    struct Format {
        std::string_view suffix;
        PreviewHint hint;
    };
    static constexpr Format formats[]{
        {"af", design},       {"afdesign", design}, {"afphoto", design},   {"afpub", design},
        {"aftemplate", design}, {"ai", design},     {"arw", catalog_only}, {"avif", raster},
        {"bmp", raster},      {"cdr", design},      {"cr2", catalog_only}, {"cr3", catalog_only},
        {"djv", design},      {"djvu", design},
        {"dng", catalog_only}, {"dxf", design},     {"eps", design},       {"gif", raster},
        {"heic", raster},     {"heif", raster},     {"hpgl", design},      {"ico", catalog_only},
        {"idml", design},     {"indd", design},     {"indt", design},      {"jfif", catalog_only},
        {"jpe", catalog_only}, {"jpeg", raster},    {"jpg", raster},       {"jxl", raster},
        {"kra", design},      {"nef", catalog_only}, {"nrw", catalog_only}, {"ora", design},
        {"orf", catalog_only}, {"pdf", design},     {"pef", catalog_only}, {"plt", design},
        {"png", raster},      {"ps", design},       {"psb", design},       {"psd", design},
        {"raf", catalog_only}, {"rw2", catalog_only}, {"srw", catalog_only}, {"svg", design},
        {"svgz", design},     {"tif", raster},      {"tiff", raster},      {"webp", raster},
        {"xcf", design}};
    static_assert(std::ranges::is_sorted(formats, {}, &Format::suffix));
    const auto dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0) return other;
    const auto ext = name.substr(dot + 1);
    std::array<char, 10> lower{};
    if (ext.empty() || ext.size() > lower.size()) return other;
    std::ranges::transform(ext, lower.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
    });
    const std::string_view key(lower.data(), ext.size());
    const auto it = std::ranges::lower_bound(formats, key, {}, &Format::suffix);
    return it != std::end(formats) && it->suffix == key ? it->hint : other;
}

[[nodiscard]] inline int mosaic_decode_rank(std::string_view name) noexcept {
    const auto hint = preview_hint(name);
    if (hint == PreviewHint::raster) return 0;
    if (hint == PreviewHint::design) return 1;
    return 2;
}

[[nodiscard]] inline bool catalog_name_has_suffix(const std::string_view name,
                                                 const std::string_view suffix) noexcept {
    return name.size() >= suffix.size() &&
           ascii_iequal(name.substr(name.size() - suffix.size()), suffix);
}

[[nodiscard]] inline bool service_catalog_file(const std::string_view name) noexcept {
    return catalog_name_has_suffix(name, ".log") ||
           ascii_iequal(name, std::string_view("Thumbs.db")) ||
           ascii_iequal(name, std::string_view("ehthumbs.db")) ||
           ascii_iequal(name, std::string_view("desktop.ini"));
}

[[nodiscard]] inline bool service_catalog_directory(const std::string_view name) noexcept {
    return ascii_iequal(name, std::string_view("@eaDir"));
}

[[nodiscard]] inline bool
visible_in_preview_catalog(const DirectoryEntry &entry,
                           const bool include_service_entries = false) noexcept {
    const std::string_view name(entry.name_utf8);
    return !name.empty() && name.front() != '.' &&
           (entry.kind == EntryKind::directory
                ? (include_service_entries || !service_catalog_directory(name))
                : (!catalog_name_has_suffix(name, ".tmp") &&
                   (include_service_entries || !service_catalog_file(name))));
}

#ifdef _WIN32
inline constexpr std::string_view kCatalogPathSeparators = "/\\";
#else
inline constexpr std::string_view kCatalogPathSeparators = "/";
#endif

[[nodiscard]] inline bool has_service_catalog_ancestor(std::string_view remaining) noexcept {
    std::size_t root_components{};
#ifdef _WIN32
    const auto is_separator = [](const char ch) {
        return kCatalogPathSeparators.find(ch) != std::string_view::npos;
    };
    if (remaining.size() >= 2 && is_separator(remaining[0]) && is_separator(remaining[1])) {
        remaining.remove_prefix(2);
        if (remaining.size() >= 6 && remaining[0] == '?' && is_separator(remaining[1]) &&
            ascii_iequal(remaining.substr(2, 3), std::string_view("UNC")) &&
            is_separator(remaining[5])) {
            remaining.remove_prefix(6);
        }
        // The server and share identify the UNC root, not folders inside it.
        root_components = 2;
    }
#endif
    for (auto separator = remaining.find_first_of(kCatalogPathSeparators);
         separator != std::string_view::npos;
         separator = remaining.find_first_of(kCatalogPathSeparators)) {
        if (separator != 0) {
            if (root_components != 0) {
                --root_components;
            } else if (service_catalog_directory(remaining.substr(0, separator))) {
                return true;
            }
        }
        remaining.remove_prefix(separator + 1);
    }
    return false;
}

[[nodiscard]] inline bool visible_in_search_results(const DirectoryEntry &entry) noexcept {
    return visible_in_preview_catalog(entry) && !has_service_catalog_ancestor(entry.path_utf8);
}

} // namespace vove::core
