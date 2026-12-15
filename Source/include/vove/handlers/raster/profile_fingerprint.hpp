#pragma once

#include "vove/color/color_transform.h"

#include "vove/core/sha256.hpp"

#include <cstddef>
#include <span>
#include <string>

namespace vove::handlers::raster {

// ICC inputs are already bounded by the color-transform contract. An empty result means that no
// actual ICC profile was embedded or assigned.
[[nodiscard]] inline std::string profile_sha256(const std::span<const std::byte> profile) {
    if (profile.empty() || profile.size() > color::kMaximumIccProfileBytes) {
        return {};
    }

    return core::sha256_hex(core::sha256(profile));
}

} // namespace vove::handlers::raster
