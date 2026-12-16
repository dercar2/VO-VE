#pragma once

#include "vove/handlers/raster/native_source.hpp"

#include <cstdint>

namespace vove::handlers::archive {

enum class ArchivePreviewStatus : std::uint8_t {
    success, unsupported_container, no_preview, malformed, resource_limit, io_error,
    source_changed, disconnected,
};

// A short read inside a range checked against the opening snapshot is an I/O
// failure, even if the native read itself reported no system error.
[[nodiscard]] constexpr ArchivePreviewStatus read_failure_status(
    const raster::NativeSourceErrorCode code) noexcept {
    using Error = raster::NativeSourceErrorCode;
    if (code == Error::source_changed) return ArchivePreviewStatus::source_changed;
    if (code == Error::disconnected) return ArchivePreviewStatus::disconnected;
    return ArchivePreviewStatus::io_error;
}

[[nodiscard]] inline ArchivePreviewStatus validate_preview_source(
    const raster::NativeSource &source) noexcept {
    const auto validation = source.validate_unchanged();
    return validation.unchanged && !validation.error
               ? ArchivePreviewStatus::success : read_failure_status(validation.error.code);
}

} // namespace vove::handlers::archive
