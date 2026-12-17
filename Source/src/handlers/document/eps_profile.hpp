#pragma once

#include "vove/handlers/raster/native_source.hpp"

#include <string>

namespace vove::handlers::document {

struct EpsProfile {
    enum class Model { unknown, gray, rgb, cmyk, lab };
    Model model{Model::unknown};
    std::string name{};
};

// Explicit Photoshop source ICC, independent of any binary EPS preview.
[[nodiscard]] EpsProfile eps_profile(const raster::NativeSource &source);

} // namespace vove::handlers::document
