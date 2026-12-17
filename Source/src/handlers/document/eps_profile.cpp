#include "eps_profile.hpp"

#include <lcms2mt.h>
#include <type_traits>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string_view>

namespace vove::handlers::document {
namespace {

constexpr std::size_t kHeaderBytes = 512U * 1024U;
constexpr std::size_t kScanBytes = 10U * 1024U * 1024U;
constexpr std::size_t kIccBytes = 4U * 1024U * 1024U;
constexpr std::size_t kNameBytes = 96; // Worker result, in UTF-8 bytes.

bool read(const raster::NativeSource &source, std::uint64_t offset, std::span<char> bytes) {
    const auto result = source.read_at(offset, std::as_writable_bytes(bytes));
    return result.ok() && result.bytes_read == bytes.size();
}

// DOS EPS may put a TIFF or metafile on either side of the PostScript section.
bool postscript(const raster::NativeSource &source, std::uint64_t &start, std::uint64_t &size) {
    std::array<char, 30> header{};
    if (!read(source, 0, header)) return false;
    const std::string_view bytes(header.data(), header.size());
    if (bytes.starts_with("%!PS")) {
        start = 0;
        size = source.size();
        return true;
    }
    if (!bytes.starts_with("\xc5\xd0\xd3\xc6")) return false;
    const auto byte = [&](std::size_t at) -> std::uint32_t {
        return static_cast<unsigned char>(header[at]);
    };
    const auto le16 = [&](std::size_t at) { return byte(at) | (byte(at + 1) << 8U); };
    const auto le32 = [&](std::size_t at) { return le16(at) | (le16(at + 2) << 16U); };
    const auto checksum = le16(28);
    if (checksum != 0xffffU) {
        unsigned sum{};
        for (const char c : bytes.substr(0, 28)) sum ^= static_cast<unsigned char>(c);
        if (sum != checksum) return false;
    }
    start = le32(4);
    size = le32(8);
    if (start < header.size() || size < 4 || start + size > source.size() ||
        (le32(12) && le32(20))) return false;
    for (const auto field : {12U, 20U}) {
        const std::uint64_t preview = le32(field), length = le32(field + 4);
        if (!preview && !length) continue;
        if (preview < header.size() || !length || preview + length > source.size() ||
            (preview < start + size && start < preview + length)) return false;
    }
    return true;
}

struct Lines {
    const raster::NativeSource &source;
    std::uint64_t start, size;
    std::size_t limit{kHeaderBytes}, fetched{};
    std::array<char, 64U * 1024U> buffer{};
    std::string_view pending{};
    std::string line{};

    bool next() {
        line.clear();
        for (;;) {
            if (pending.empty()) {
                if (fetched == size) return !line.empty();
                if (fetched == limit) return false;
                const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(
                    size - fetched, std::min(buffer.size(), limit - fetched)));
                if (!read(source, start + fetched, std::span(buffer).first(n))) return false;
                pending = {buffer.data(), n};
                if (!fetched && !pending.starts_with("%!PS")) return false;
                fetched += n;
            }
            if (line.empty()) {
                const auto first = pending.find_first_not_of("\r\n");
                pending.remove_prefix(std::min(first, pending.size()));
                if (pending.empty()) continue;
            }
            const auto part = pending.substr(0, pending.find_first_of("\r\n"));
            if (line.size() + part.size() > 4096) return false;
            line.append(part);
            pending.remove_prefix(part.size());
            if (pending.empty()) continue;
            pending.remove_prefix(1);
            if (!line.empty()) return true;
        }
    }
};

std::uint32_t be32(std::string_view bytes, std::size_t offset) {
    std::uint32_t value{};
    for (const char c : bytes.substr(offset, 4)) {
        value = (value << 8) | static_cast<unsigned char>(c);
    }
    return value;
}

// Bound localized records before Little CMS allocates the table. Reject names
// that would be silently shortened by a NUL or a broken UTF-16 pair.
bool valid_description(std::string_view tag) {
    const auto n = be32(tag, 8);
    if (tag.starts_with("desc")) {
        if (n < 2 || n > tag.size() - 12 || tag[12 + n - 1] != '\0') return false;
        const auto text = tag.substr(12, n - 1);
        return std::all_of(text.begin(), text.end(),
                           [](unsigned char c) { return c >= 32 && c < 127; });
    }
    if (!tag.starts_with("mluc") || !n || n > 256 || 16 + n * 12 > tag.size() ||
        be32(tag, 12) != 12) return false;
    for (std::size_t i = 16; i < 16 + n * 12; i += 12) {
        const auto len = be32(tag, i + 4), at = be32(tag, i + 8);
        if (at < 16 + n * 12 || at > tag.size() || len > tag.size() - at ||
            (at | len) % 2 || len > 1024) return false;
        bool pair{};
        for (auto j = at; j < at + len; j += 2) {
            const auto c = (static_cast<unsigned char>(tag[j]) << 8) |
                           static_cast<unsigned char>(tag[j + 1]);
            if (c < 32 || (c >= 127 && c < 160) ||
                pair != (c >= 0xdc00 && c <= 0xdfff)) return false;
            pair = c >= 0xd800 && c <= 0xdbff;
        }
        if (pair) return false;
    }
    return true;
}

bool valid_tags(std::string_view icc) {
    if (icc.size() < 132 || be32(icc, 0) != icc.size()) return false;
    const auto count = be32(icc, 128);
    if (count > 256 || 132 + count * 12 > icc.size()) return false;
    bool found{};
    for (std::size_t pos = 132; pos < 132 + count * 12; pos += 12) {
        const auto offset = be32(icc, pos + 4), length = be32(icc, pos + 8);
        if (offset < 132 + count * 12 || offset > icc.size() ||
            length < 8 || length > icc.size() - offset) return false;
        if (icc.substr(pos, 4) != "desc") continue;
        if (found || length < 12 || length > 65536 ||
            !valid_description(icc.substr(offset, length))) return false;
        found = true;
    }
    return found;
}

EpsProfile description(std::string_view icc) {
    if (!valid_tags(icc)) return {};
    const std::unique_ptr<std::remove_pointer_t<cmsContext>, decltype(&cmsDeleteContext)>
        ctx(cmsCreateContext(nullptr, nullptr), cmsDeleteContext);
    if (!ctx) return {};
    const auto close = [&](void *p) { cmsCloseProfile(ctx.get(), p); };
    const std::unique_ptr<void, decltype(close)> profile(
        cmsOpenProfileFromMem(ctx.get(), icc.data(), static_cast<cmsUInt32Number>(icc.size())), close);
    if (!profile) return {};
    const auto kind = cmsGetDeviceClass(ctx.get(), profile.get());
    if (kind != cmsSigInputClass && kind != cmsSigDisplayClass &&
        kind != cmsSigOutputClass && kind != cmsSigColorSpaceClass) return {};
    const auto pcs = cmsGetPCS(ctx.get(), profile.get());
    if (pcs != cmsSigXYZData && pcs != cmsSigLabData) return {};
    EpsProfile::Model model{};
    switch (cmsGetColorSpace(ctx.get(), profile.get())) {
    case cmsSigRgbData: model = EpsProfile::Model::rgb; break;
    case cmsSigCmykData: model = EpsProfile::Model::cmyk; break;
    case cmsSigGrayData: model = EpsProfile::Model::gray; break;
    case cmsSigLabData: model = EpsProfile::Model::lab; break;
    default: return {};
    }
    const auto *text = static_cast<const cmsMLU *>(
        cmsReadTag(ctx.get(), profile.get(), cmsSigProfileDescriptionTag));
    if (!text) return {};
    const auto n = cmsMLUgetUTF8(ctx.get(), text, "en", "US", nullptr, 0);
    if (n < 2 || n > kNameBytes + 1) return {};
    std::string name(n, '\0');
    if (cmsMLUgetUTF8(ctx.get(), text, "en", "US", name.data(), n) != n) return {};
    name.pop_back();
    if (name.find_first_not_of(' ') == name.npos) return {};
    return {model, std::move(name)};
}

bool hex_block(Lines &lines, std::string &bytes, std::optional<std::size_t> resource_size) {
    // Resources have a decimal size; the -1 ICC block carries its own size in bytes 0..3.
    const auto end = resource_size ? "%EndPhotoshop" : "%%EndICCProfile";
    auto expected = resource_size.value_or(4);
    int high = -1;
    bytes.clear();
    while (lines.next()) {
        if (lines.line == end) return high < 0 && bytes.size() == expected;
        if (lines.line.front() != '%') return false;
        for (char c : std::string_view(lines.line).substr(1)) {
            if (c == ' ' || c == '\t') continue;
            int digit;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return false;
            if (high < 0) {
                high = digit;
            } else {
                if (bytes.size() == expected) return false;
                bytes.push_back(static_cast<char>((high << 4) | digit));
                high = -1;
                if (bytes.size() == 4 && !resource_size) {
                    expected = be32(bytes, 0);
                    if (expected < 132 || expected > kIccBytes) return false;
                    bytes.reserve(expected);
                }
            }
        }
    }
    return false;
}

EpsProfile header_profile(Lines &lines) {
    constexpr std::string_view resources = "%BeginPhotoshop: ";
    if (!lines.next() || (lines.line != "%!PS" && !lines.line.starts_with("%!PS-Adobe-"))) return {};
    bool photoshop{}, comments = true;
    std::string bytes;
    while (lines.next()) {
        const std::string_view line = lines.line;
        if (line == "%%BeginICCProfile: (Photoshop Profile) -1 Hex") {
            if (!photoshop) return {};
            lines.limit = kScanBytes;
            if (!hex_block(lines, bytes, std::nullopt)) return {};
            while (lines.next() && lines.line.starts_with('%')) {
                if (lines.line.starts_with("%%BeginICCProfile")) return {};
                if (lines.line.starts_with("%%Begin") || lines.line.starts_with("%!") ||
                    lines.line == "%begin_xml_code") break;
            }
            return description(bytes);
        }
        // Photoshop emits empty prolog/setup pairs and image resources *after*
        // EndComments. Never search arbitrary DSC sections, previews or PS code.
        if (line == "%%EndComments") {
            comments = false;
        } else if (line == "%%BeginProlog" || line == "%%BeginSetup") {
            const auto end = line == "%%BeginProlog" ? "%%EndProlog" : "%%EndSetup";
            if (!lines.next() || lines.line != end) return {};
        } else if (line.starts_with(resources)) {
            const auto size = line.substr(resources.size());
            std::uint32_t count{};
            const auto parsed = std::from_chars(size.data(), size.data() + size.size(), count);
            if (parsed.ec != std::errc{} || parsed.ptr != size.data() + size.size() ||
                count > kHeaderBytes / 2 || !hex_block(lines, bytes, count)) return {};
        } else if (line.starts_with("%ImageData: ") || line.starts_with("%ADO_ContainsXMP:")) {
            continue;
        } else if (comments && line.starts_with("%%Creator:")) {
            constexpr std::string_view creator = "%%Creator: Adobe Photoshop";
            if (photoshop || !line.starts_with(creator) ||
                (line.size() > creator.size() && line[creator.size()] != ' ')) return {};
            photoshop = true;
        } else if (!comments || !line.starts_with("%%") || line.starts_with("%%Begin") ||
                   line.starts_with("%%End") || line.starts_with("%%Page:") ||
                   line.starts_with("%%Trailer") || line.starts_with("%%EOF")) {
            return {};
        }
    }
    return {};
}

} // namespace

EpsProfile eps_profile(const raster::NativeSource &source) try {
    std::uint64_t start{}, size{};
    if (!postscript(source, start, size)) return {};
    Lines lines{source, start, size};
    auto profile = header_profile(lines);
    if (!profile.name.empty() && !source.validate_unchanged().unchanged) return {};
    return profile;
} catch (const std::bad_alloc &) {
    return {};
}

} // namespace vove::handlers::document
