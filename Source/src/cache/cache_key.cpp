#include "vove/cache/cache_key.hpp"

#include "vove/core/sha256.hpp"

#include <bit>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace vove::cache {
namespace {

void append_u32(std::vector<std::byte> &output, const std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        output.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

void append_u64(std::vector<std::byte> &output, const std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        output.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

void append_string(std::vector<std::byte> &output, const std::string_view value) {
    if (value.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::length_error("cache key string exceeds the serialization limit");
    }
    append_u32(output, static_cast<std::uint32_t>(value.size()));
    for (const char character : value) {
        output.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
    }
}

void append_source(std::vector<std::byte> &output, const SourceStamp &stamp) {
    append_string(output, stamp.source_identity_utf8);
    append_u64(output, stamp.size_bytes);
    append_u64(output, static_cast<std::uint64_t>(stamp.modified_unix_ns));
    output.push_back(stamp.stable_file_id ? std::byte{1} : std::byte{0});
    if (stamp.stable_file_id) append_string(output, *stamp.stable_file_id);
}

} // namespace

std::string CacheDigest::hex() const {
    return core::sha256_hex(std::bit_cast<core::Sha256Digest>(bytes));
}

std::vector<std::byte> serialize_cache_key(const CacheKey &key) {
    std::vector<std::byte> output;
    output.reserve(128 + key.source.source_identity_utf8.size() + key.handler_id.size() +
                   key.color_policy_version.working_profile_fingerprint.size());
    append_string(output, "VOVE-CACHE-KEY");
    append_u32(output, kCacheKeySchemaVersion);
    append_source(output, key.source);
    append_string(output, key.handler_id);
    append_u32(output, key.handler_version);
    append_u32(output, key.render_policy_version);
    append_u32(output, key.color_policy_version.version);
    append_u32(output, key.canonical_edge);
    append_string(output, key.color_policy_version.working_profile_fingerprint);
    append_u32(output, key.page_index);
    return output;
}

std::vector<std::byte> serialize_cache_locator(const CacheLocatorKey &key) {
    std::vector<std::byte> output;
    output.reserve(112 + key.catalog_source.source_identity_utf8.size() +
                   key.color_policy_version.working_profile_fingerprint.size());
    append_string(output, "VOVE-CACHE-LOCATOR");
    append_u32(output, 1);
    append_source(output, key.catalog_source);
    append_u32(output, key.routing_policy_version);
    append_u32(output, key.render_policy_version);
    append_u32(output, key.color_policy_version.version);
    append_string(output, key.color_policy_version.working_profile_fingerprint);
    append_u32(output, key.page_index);
    // Preserve existing 512px offline locators; larger pane artifacts have separate identities.
    if (key.canonical_edge != kThumbnailCanonicalEdge) {
        append_u32(output, key.canonical_edge);
    }
    return output;
}

CacheDigest hash_bytes(const std::span<const std::byte> bytes) {
    return {.bytes = std::bit_cast<decltype(CacheDigest::bytes)>(core::sha256(bytes))};
}

CacheDigest hash_cache_key(const CacheKey &key) {
    return hash_bytes(serialize_cache_key(key));
}

CacheDigest hash_cache_locator(const CacheLocatorKey &key) {
    return hash_bytes(serialize_cache_locator(key));
}

CacheDigest hash_locator_binding(const std::string_view locator_digest_hex,
                                 const std::string_view artifact_digest_hex) {
    constexpr std::string_view domain = "VOVE-LOCATOR-BINDING-V1";
    if (locator_digest_hex.size() > std::numeric_limits<std::uint32_t>::max() ||
        artifact_digest_hex.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::length_error("locator binding digest exceeds the serialization limit");
    }
    std::string serialized;
    serialized.reserve(domain.size() + locator_digest_hex.size() + artifact_digest_hex.size() + 2);
    serialized.append(domain);
    serialized.push_back('\0');
    serialized.append(locator_digest_hex);
    serialized.push_back('\0');
    serialized.append(artifact_digest_hex);
    return hash_bytes({reinterpret_cast<const std::byte *>(serialized.data()), serialized.size()});
}

} // namespace vove::cache
