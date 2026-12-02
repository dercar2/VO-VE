#pragma once

#include "vove/core/catalog_visibility.hpp"

#include <string_view>

namespace vove::preview {

[[nodiscard]] inline bool is_service_preview_source(const std::string_view path) noexcept {
    const auto separator = path.find_last_of(core::kCatalogPathSeparators);
    const auto name = separator == std::string_view::npos ? path : path.substr(separator + 1);
    return core::catalog_name_has_suffix(name, ".tmp") || core::service_catalog_file(name) ||
           core::has_service_catalog_ancestor(path);
}

} // namespace vove::preview
