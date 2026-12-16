#pragma once

#include "vove/handlers/archive/preview_status.hpp"
#include "vove/handlers/cdr/embedded_preview.hpp"

#include <string>

namespace vove::handlers::affinity {

using AffinityPreviewStatus = archive::ArchivePreviewStatus;

struct AffinityPreviewResult {
    AffinityPreviewStatus status{AffinityPreviewStatus::malformed};
    cdr::CdrEmbeddedCandidate candidate;
    std::string diagnostic;

    [[nodiscard]] bool ok() const noexcept {
        return status == AffinityPreviewStatus::success && !candidate.encoded_image.empty();
    }
};

// Extracts only the header-referenced document thumbnail, never placed artwork.
// Supports the observed single-PNG Thmb layout in Prsn archives (versions 7-12).
// The candidate's page_one is false (no page-count claim).
// CDR limits bound metadata bytes, PNG chunk count, encoded bytes and estimated
// RGBA decode bytes respectively. Values above the CDR hard caps are rejected.
[[nodiscard]] AffinityPreviewResult
extract_affinity_embedded_previews(const raster::NativeSource &source,
                                  const cdr::CdrPreviewLimits &limits = {});

} // namespace vove::handlers::affinity
