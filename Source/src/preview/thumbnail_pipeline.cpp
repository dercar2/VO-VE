#include "vove/preview/thumbnail_pipeline.hpp"

#include "vove/cache/qoi_codec.hpp"
#include "vove/preview/filename_policy.hpp"
#include "vove/preview/rgba_scaler.hpp"

#include <utility>

namespace vove::preview {
namespace {

[[nodiscard]] std::uint32_t cache_edge(const std::uint32_t presentation_edge) noexcept {
    auto edge = cache::kThumbnailCanonicalEdge;
    while (edge < presentation_edge && edge < cache::kMaxArtifactDimension) {
        edge *= 2U;
    }
    return edge;
}

[[nodiscard]] ThumbnailPipelineResult
failure(const ThumbnailPipelineStatus status, std::string diagnostic, const bool from_cache = false,
        const PreviewFreshness freshness = PreviewFreshness::verified) {
    ThumbnailPipelineResult result;
    result.status = status;
    result.diagnostic = std::move(diagnostic);
    result.from_cache = from_cache;
    result.freshness = freshness;
    return result;
}

struct MaterializeOptions {
    std::uint32_t presentation_edge{};
    std::uint32_t page_index{};
    bool from_cache{};
    PreviewFreshness freshness{PreviewFreshness::verified};
};

[[nodiscard]] ThumbnailPipelineResult
materialize(const cache::ArtifactData &artifact, const MaterializeOptions options,
            std::optional<cache::QoiDecodeResult> validated = {}) {
    auto decoded = validated ? std::move(*validated) : cache::decode_qoi_rgba8(artifact.payload);
    if (!decoded.ok() || decoded.width != artifact.metadata.width ||
        decoded.height != artifact.metadata.height) {
        return failure(ThumbnailPipelineStatus::internal_error,
                       decoded.error.empty() ? "cached QOI dimensions do not match metadata"
                                             : decoded.error,
                       options.from_cache, options.freshness);
    }
    auto width = decoded.width;
    auto height = decoded.height;
    auto pixels = std::move(decoded.rgba8);
    if (width > options.presentation_edge || height > options.presentation_edge) {
        auto scaled = scale_rgba8_to_edge(pixels, width, height, options.presentation_edge);
        if (!scaled.ok()) {
            return failure(ThumbnailPipelineStatus::internal_error, std::move(scaled.error),
                           options.from_cache, options.freshness);
        }
        width = scaled.width;
        height = scaled.height;
        pixels = std::move(scaled.rgba8);
    }
    return {.cache_key_digest = artifact.cache_key_digest,
            .status = ThumbnailPipelineStatus::success,
            .width = width,
            .height = height,
            .page_index = options.page_index,
            .page_count = artifact.metadata.page_count,
            .source_color_model = artifact.metadata.source_color_model,
            .provenance = artifact.metadata.provenance,
            .source_profile_name = artifact.color_identity.source_profile_name,
            .source_profile_fingerprint = artifact.color_identity.source_profile_fingerprint,
            .rgba8 = std::move(pixels),
            .diagnostic = {},
            .from_cache = options.from_cache,
            .freshness = options.freshness};
}

void cache_save_failed(ThumbnailPipelineResult &result, std::string diagnostic) {
    result.cache_key_digest = {};
    result.from_cache = false;
    result.diagnostic =
        diagnostic.empty() ? "preview cache persistence failed" : std::move(diagnostic);
}

void revoke_locator_tiers(cache::PersistentThumbnailCache &cache, cache::CacheLocatorKey locator) {
    for (auto edge = cache::kThumbnailCanonicalEdge; edge <= cache::kMaxArtifactDimension;
         edge *= 2U) {
        locator.canonical_edge = edge;
        static_cast<void>(cache.erase_locator(locator));
    }
}

[[nodiscard]] bool permits_offline_fallback(const ThumbnailPipelineStatus status) noexcept {
    return status == ThumbnailPipelineStatus::disconnected ||
           status == ThumbnailPipelineStatus::timed_out;
}

[[nodiscard]] bool revokes_offline_locator(const ThumbnailPipelineStatus status) noexcept {
    return status == ThumbnailPipelineStatus::source_changed ||
           status == ThumbnailPipelineStatus::source_not_found ||
           status == ThumbnailPipelineStatus::permission_denied ||
           status == ThumbnailPipelineStatus::authentication_failed;
}

[[nodiscard]] bool defers_profile(const std::string_view handler) noexcept {
    return handler == kMuPdfThumbnailHandlerId || handler == kCdrEmbeddedPreviewHandlerId ||
           handler == kPostScriptPreviewHandlerId;
}

[[nodiscard]] bool profile_budget_exhausted(const ThumbnailPipelineStatus status) noexcept {
    return status == ThumbnailPipelineStatus::timed_out ||
           status == ThumbnailPipelineStatus::processing_timed_out ||
           status == ThumbnailPipelineStatus::memory_limit ||
           status == ThumbnailPipelineStatus::resource_limit ||
           status == ThumbnailPipelineStatus::pdf_input_too_large;
}

// publish() replaces the file before indexing it, and removes it if indexing fails.
// Give a profile upgrade its own destination until the new locator is bound.
[[nodiscard]] cache::CacheKey profiled_key(cache::CacheKey key) {
    key.handler_id += ".profiled";
    return key;
}

[[nodiscard]] cache::CacheLookupResult lookup_preview(cache::PersistentThumbnailCache &cache,
                                                       cache::CacheKey &key,
                                                       const std::int64_t access_unix_ns) {
    auto hit = cache.lookup(key, access_unix_ns);
    if (hit.kind == cache::CacheLookupKind::miss && defers_profile(key.handler_id)) {
        auto upgraded = profiled_key(key);
        hit = cache.lookup(upgraded, access_unix_ns);
        if (hit.thumbnail) {
            key = std::move(upgraded);
        }
    }
    return hit;
}

// A catalog locator need not identify the revision resolved for this request. On a
// failed optional write keep only bindings to exact artifacts of this same document.
void revoke_stale_locators(cache::PersistentThumbnailCache &cache, cache::CacheLocatorKey locator,
                           cache::CacheKey key, const std::int64_t access_unix_ns) {
    for (auto edge = cache::kThumbnailCanonicalEdge; edge <= cache::kMaxArtifactDimension;
         edge *= 2U) {
        locator.canonical_edge = edge;
        key.canonical_edge = edge;
        const auto bound = cache.lookup_locator(locator, access_unix_ns);
        if (bound.kind == cache::CacheLookupKind::miss) {
            continue;
        }
        if (bound.thumbnail && bound.thumbnail->artifact) {
            const auto &digest = bound.thumbnail->artifact->cache_key_digest;
            if (digest == cache::hash_cache_key(key) ||
                digest == cache::hash_cache_key(profiled_key(key))) {
                continue;
            }
        }
        static_cast<void>(cache.erase_locator(locator));
    }
}

} // namespace

ThumbnailPipeline::ThumbnailPipeline(cache::PersistentThumbnailCache &cache,
                                     ThumbnailRenderer renderer,
                                     ThumbnailSourceResolver source_resolver,
                                     ThumbnailColorPolicyResolver color_policy_resolver)
    : cache_(cache), renderer_(std::move(renderer)), source_resolver_(std::move(source_resolver)),
      color_policy_resolver_(std::move(color_policy_resolver)) {}

cache::CacheKey ThumbnailPipeline::make_cache_key(const ThumbnailPipelineRequest &request) {
    cache::ColorPolicyIdentity color_policy{kThumbnailColorPolicyVersion};
    color_policy.working_profile_fingerprint = request.color_policy_fingerprint;
    return {.source = request.source,
            .handler_id = request.handler_id,
            .handler_version = request.handler_version,
            .render_policy_version = kThumbnailRenderPolicyVersion,
            .color_policy_version = std::move(color_policy),
            .canonical_edge = cache_edge(request.canonical_edge),
            .page_index = request.page_index};
}

cache::CacheLocatorKey
ThumbnailPipeline::make_cache_locator(const ThumbnailPipelineRequest &request) {
    cache::ColorPolicyIdentity color_policy{kThumbnailColorPolicyVersion};
    color_policy.working_profile_fingerprint = request.color_policy_fingerprint;
    return {.catalog_source = request.source,
            .routing_policy_version = kThumbnailRoutingPolicyVersion,
            .render_policy_version = kThumbnailRenderPolicyVersion,
            .color_policy_version = std::move(color_policy),
            .page_index = request.page_index,
            .canonical_edge = cache_edge(request.canonical_edge)};
}

ThumbnailPipelineResult ThumbnailPipeline::fetch(const ThumbnailPipelineRequest &request) {
    if (request.source.source_identity_utf8.empty() || request.handler_id.empty() ||
        request.handler_version == 0 || request.page_index >= cache::kMaxArtifactPageCount ||
        request.canonical_edge == 0 || request.canonical_edge > cache::kMaxArtifactDimension) {
        return failure(ThumbnailPipelineStatus::internal_error, "thumbnail request is invalid");
    }
    // Do not read the file or reuse an earlier thumbnail for ignored service files.
    if (is_service_preview_source(request.source.source_identity_utf8)) {
        return failure(ThumbnailPipelineStatus::unsupported, "service files have no preview");
    }

    auto resolved_request = request;
    if (color_policy_resolver_) {
        auto color_policy = color_policy_resolver_(request);
        if (!color_policy.empty()) {
            resolved_request.color_policy_fingerprint = std::move(color_policy);
        }
    }
    auto locator = make_cache_locator(resolved_request);
    const auto revoke_locators = [&] { revoke_locator_tiers(cache_, locator); };
    const auto materialize_offline = [&]() -> ThumbnailPipelineResult {
        auto offline_locator = locator;
        auto cached = cache_.lookup_locator(offline_locator, request.access_unix_ns);
        for (auto edge = locator.canonical_edge * 2U;
             cached.kind == cache::CacheLookupKind::miss && edge <= cache::kMaxArtifactDimension;
             edge *= 2U) {
            offline_locator.canonical_edge = edge;
            cached = cache_.lookup_locator(offline_locator, request.access_unix_ns);
        }
        for (auto edge = locator.canonical_edge / 2U;
             cached.kind == cache::CacheLookupKind::miss && edge >= cache::kThumbnailCanonicalEdge;
             edge /= 2U) {
            offline_locator.canonical_edge = edge;
            cached = cache_.lookup_locator(offline_locator, request.access_unix_ns);
        }
        if (cached.kind == cache::CacheLookupKind::error) {
            return failure(ThumbnailPipelineStatus::internal_error,
                           cached.error.empty() ? "offline cache lookup failed" : cached.error);
        }
        if ((cached.kind != cache::CacheLookupKind::memory_hit &&
             cached.kind != cache::CacheLookupKind::disk_hit) ||
            !cached.thumbnail || !cached.thumbnail->artifact) {
            return failure(ThumbnailPipelineStatus::disconnected,
                           "verified source is offline and no local preview is available");
        }
        auto result = materialize(*cached.thumbnail->artifact,
                                  {.presentation_edge = request.canonical_edge,
                                   .page_index = request.page_index,
                                   .from_cache = true,
                                   .freshness = PreviewFreshness::offline_unverified},
                                  std::move(cached.thumbnail->decoded));
        if (!result.ok()) {
            static_cast<void>(cache_.erase_locator(offline_locator));
        }
        return result;
    };

    if (request.offline_cache_only) {
        if (!request.password_utf8.empty()) {
            return failure(ThumbnailPipelineStatus::disconnected,
                           "password-protected previews are not persisted for offline use");
        }
        return materialize_offline();
    }

    if (source_resolver_) {
        auto resolved = source_resolver_(resolved_request);
        if (!resolved.ok()) {
            if (request.allow_offline_fallback && request.password_utf8.empty() &&
                permits_offline_fallback(resolved.status)) {
                auto offline = materialize_offline();
                if (offline.ok()) {
                    return offline;
                }
            } else if (revokes_offline_locator(resolved.status)) {
                revoke_locators();
            }
            return failure(resolved.status, std::move(resolved.diagnostic));
        }
        resolved_request.source = std::move(resolved.source);
        resolved_request.handler_id = std::move(resolved.handler_id);
        resolved_request.handler_version = resolved.handler_version;
        resolved_request.color_policy_fingerprint = std::move(resolved.color_policy_fingerprint);
        if (resolved_request.handler_id.empty() || resolved_request.handler_version == 0) {
            return failure(ThumbnailPipelineStatus::internal_error,
                           "thumbnail source resolver returned an invalid handler identity");
        }
    }

    const auto key = make_cache_key(resolved_request);
    if (!resolved_request.password_utf8.empty()) {
        return render_and_publish(resolved_request, key, locator, false);
    }
    const bool document = defers_profile(key.handler_id);
    const auto discard_stale_bindings = [&] {
        if (document) {
            revoke_stale_locators(cache_, locator, key, request.access_unix_ns);
        } else {
            revoke_locators();
        }
    };
    const auto finish = [&](ThumbnailPipelineResult result) {
        if (!result.ok() || !resolved_request.extended_limits ||
            key.canonical_edge <= cache::kThumbnailCanonicalEdge) {
            return result;
        }
        const auto derivation_failed = [&](std::string error) {
            discard_stale_bindings();
            if (document) {
                // The requested tier is still durable even if an optional smaller one failed.
                result.diagnostic = std::move(error);
            } else {
                cache_save_failed(result, std::move(error));
            }
        };
        // Derive the grid and smaller pane tiers from these pixels, including a large cache hit.
        for (auto edge = cache::kThumbnailCanonicalEdge; edge < key.canonical_edge; edge *= 2U) {
            auto canonical_key = key;
            canonical_key.canonical_edge = edge;
            auto canonical_locator = locator;
            canonical_locator.canonical_edge = edge;
            auto destination = canonical_key;
            if (document) {
                const auto existing = lookup_preview(cache_, destination, request.access_unix_ns);
                if (existing.thumbnail && existing.thumbnail->artifact) {
                    if (!existing.thumbnail->artifact->color_identity.source_profile_name.empty() ||
                        result.source_profile_name.empty()) {
                        if (!existing.thumbnail->index_record ||
                            !cache_.bind_locator(canonical_locator, destination)) {
                            derivation_failed("canonical thumbnail binding failed");
                            break;
                        }
                        continue;
                    }
                    destination = profiled_key(canonical_key);
                }
            }
            auto scaled = scale_rgba8_to_edge(result.rgba8, result.width, result.height, edge);
            if (!scaled.ok()) {
                derivation_failed(std::move(scaled.error));
                break;
            }
            auto encoded = cache::encode_qoi_rgba8(scaled.rgba8, scaled.width, scaled.height,
                                                   static_cast<std::size_t>(scaled.width) * 4U);
            if (!encoded.ok()) {
                derivation_failed(std::move(encoded.error));
                break;
            }
            const auto published =
                cache_.publish({.key = destination,
                                .metadata = {.encoding = cache::ArtifactEncoding::qoi_rgba8,
                                             .width = scaled.width,
                                             .height = scaled.height,
                                             .payload_bytes = 0,
                                             .payload_crc32 = 0,
                                             .page_count = result.page_count,
                                             .source_color_model = result.source_color_model,
                                             .provenance = result.provenance},
                                .payload = encoded.bytes,
                                .source_profile_name = result.source_profile_name,
                                .source_profile_fingerprint = result.source_profile_fingerprint,
                                .access_unix_ns = resolved_request.access_unix_ns});
            if (!published.published || !published.index_published ||
                !cache_.bind_locator(canonical_locator, destination)) {
                derivation_failed(published.error.empty() ? "canonical thumbnail publication failed"
                                                          : published.error);
                break;
            }
            if (destination != canonical_key) {
                static_cast<void>(cache_.erase(canonical_key));
            }
        }
        return result;
    };
    const auto use_cached = [&](cache::CacheLookupResult &cached) {
        if (!cached.thumbnail || !cached.thumbnail->artifact) {
            return failure(ThumbnailPipelineStatus::internal_error,
                           "cache hit did not contain an artifact");
        }
        return materialize(*cached.thumbnail->artifact,
                           {.presentation_edge = resolved_request.canonical_edge,
                            .page_index = resolved_request.page_index,
                            .from_cache = true},
                           std::move(cached.thumbnail->decoded));
    };
    auto hit_key = key;
    auto cached = lookup_preview(cache_, hit_key, request.access_unix_ns);
    const bool selected_document = document && resolved_request.selected_view;
    const bool deferred_profile =
        selected_document && cached.thumbnail && cached.thumbnail->artifact &&
        cached.thumbnail->artifact->color_identity.source_profile_name.empty();
    cache::CacheLookupResult fallback;
    if (deferred_profile) {
        fallback = std::move(cached);
        hit_key = profiled_key(key);
        // A previous attempt may have saved the new artifact but failed to bind it.
        cached = cache_.lookup(hit_key, request.access_unix_ns);
        // A smaller pane can use an already inspected larger preview. Only selection
        // pays for these local lookups, and only after the exact source was resolved.
        if (cached.kind == cache::CacheLookupKind::miss) {
            for (auto edge = key.canonical_edge * 2U; edge <= cache::kMaxArtifactDimension; edge *= 2U) {
                auto larger = key;
                larger.canonical_edge = edge;
                auto ready = lookup_preview(cache_, larger, request.access_unix_ns);
                if (!ready.thumbnail || !ready.thumbnail->artifact ||
                    ready.thumbnail->artifact->color_identity.source_profile_name.empty()) continue;
                auto result = use_cached(ready);
                if (result.ok()) return result;
            }
        }
    }

    const auto fetch_tier = [&] {
        if (cached.kind == cache::CacheLookupKind::memory_hit ||
            cached.kind == cache::CacheLookupKind::disk_hit) {
            auto result = use_cached(cached);
            if (result.ok()) {
                if (!cached.thumbnail->index_record || !cache_.bind_locator(locator, hit_key)) {
                    cache_save_failed(result, cached.error.empty()
                                                  ? "thumbnail cache locator publication failed"
                                                  : std::move(cached.error));
                }
                return result;
            }
            static_cast<void>(cache_.erase(hit_key));
        }
        const auto *pixels = deferred_profile && key.handler_id == kPostScriptPreviewHandlerId
                                 ? fallback.thumbnail->artifact.get() : nullptr;
        return render_and_publish(resolved_request, hit_key, locator, true, pixels);
    };
    auto rendered = fetch_tier();
    if (revokes_offline_locator(rendered.status)) {
        revoke_locators();
        return rendered;
    }
    const bool unsaved = rendered.ok() && rendered.cache_key_digest == cache::CacheDigest{};
    const bool limited = selected_document && profile_budget_exhausted(rendered.status);
    if (unsaved || limited) {
        discard_stale_bindings();
        // A pane request can be larger than the grid. Never verify pixels via the weak locator
        // or publish a smaller fallback as though the requested tier had been reached.
        for (auto edge = key.canonical_edge / 2U;
             limited && !fallback.thumbnail && edge >= cache::kThumbnailCanonicalEdge; edge /= 2U) {
            auto smaller = key;
            smaller.canonical_edge = edge;
            fallback = lookup_preview(cache_, smaller, request.access_unix_ns);
        }
        if (fallback.thumbnail) {
            auto result = use_cached(fallback);
            if (result.ok()) {
                result.diagnostic = std::move(rendered.diagnostic);
                return result;
            }
        }
        if (document) {
            return rendered;
        }
    } else if (deferred_profile && rendered.ok()) {
        static_cast<void>(cache_.erase(key));
    }
    return finish(std::move(rendered));
}

ThumbnailPipelineResult ThumbnailPipeline::render_and_publish(
    const ThumbnailPipelineRequest &request, const cache::CacheKey &key,
    const cache::CacheLocatorKey &locator, const bool allow_persistent_cache,
    const cache::ArtifactData *eps_pixels) {
    if (!renderer_) {
        return failure(ThumbnailPipelineStatus::internal_error,
                       "thumbnail renderer is unavailable");
    }
    auto render_request = request;
    render_request.canonical_edge = key.canonical_edge;
    render_request.eps_profile_only = eps_pixels != nullptr;
    auto rendered = renderer_(render_request);
    if (rendered.status != ThumbnailPipelineStatus::success) {
        auto result = failure(rendered.status, std::move(rendered.diagnostic));
        if (rendered.status == ThumbnailPipelineStatus::worker_start_failed) {
            result.startup_diagnostic = rendered.startup_diagnostic;
        }
        return result;
    }

    if (eps_pixels) {
        const auto model = rendered.metadata.source_color_model;
        rendered.metadata = eps_pixels->metadata;
        rendered.metadata.source_color_model = model;
    }
    const auto &payload = eps_pixels ? eps_pixels->payload : rendered.qoi_payload;
    if (rendered.metadata.encoding != cache::ArtifactEncoding::qoi_rgba8 ||
        rendered.metadata.page_count == 0 ||
        rendered.metadata.page_count > cache::kMaxArtifactPageCount ||
        rendered.metadata.source_color_model > cache::ColorModel::indexed ||
        rendered.metadata.provenance > cache::PreviewProvenance::embedded_preview) {
        return failure(ThumbnailPipelineStatus::internal_error,
                       "renderer returned inconsistent metadata");
    }

    std::optional<cache::QoiDecodeResult> decoded;
    cache::CacheDigest digest;
    std::string persistence_error;
    if (allow_persistent_cache && key.handler_id != request.handler_id &&
        rendered.source_profile_name.empty()) {
        // An inconclusive inspection must not replace the catalog artifact.
        persistence_error = "document profile inspection returned no metadata";
        decoded = cache::decode_qoi_rgba8(payload);
    } else if (allow_persistent_cache) {
        auto published =
            cache_.publish({.key = key,
                            .metadata = rendered.metadata,
                            .payload = payload,
                            .source_profile_name = rendered.source_profile_name,
                            .source_profile_fingerprint = rendered.source_profile_fingerprint,
                            .access_unix_ns = request.access_unix_ns});
        decoded = std::move(published.decoded);
        digest = published.cache_key_digest;
        if (!published.published || !published.index_published) {
            persistence_error = published.error.empty() ? "thumbnail cache publication failed"
                                                        : std::move(published.error);
        } else if (!cache_.bind_locator(locator, key)) {
            persistence_error = "thumbnail cache locator publication failed";
        }
    } else {
        decoded = cache::decode_qoi_rgba8(payload);
    }

    if (!decoded) {
        if (allow_persistent_cache && !defers_profile(request.handler_id)) {
            revoke_locator_tiers(cache_, locator);
        }
        return failure(ThumbnailPipelineStatus::internal_error,
                       persistence_error.empty() ? "renderer returned an invalid QOI preview"
                                                 : std::move(persistence_error));
    }
    const cache::ArtifactData artifact{
        .metadata = rendered.metadata,
        .cache_key_digest = digest,
        .color_identity = {.source_profile_name = std::move(rendered.source_profile_name),
                           .source_profile_fingerprint =
                               std::move(rendered.source_profile_fingerprint)},
        .payload = {}};
    auto result = materialize(
        artifact, {.presentation_edge = request.canonical_edge, .page_index = request.page_index},
        std::move(decoded));
    if (result.ok() && !persistence_error.empty()) {
        cache_save_failed(result, std::move(persistence_error));
    }
    return result;
}

} // namespace vove::preview
