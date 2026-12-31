#pragma once

#include "vove/worker/protocol.hpp"

#include <cstdio>
#include <vector>

namespace vove::handlers::document {

struct DjvuPage {
    worker::ResultStatus status{worker::ResultStatus::malformed_source};
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t pages{};
    std::vector<std::byte> rgba;
};

[[nodiscard]] DjvuPage render_djvu(std::FILE *input, std::uint64_t size,
                                   std::uint32_t index, std::uint32_t edge) noexcept;

} // namespace vove::handlers::document
