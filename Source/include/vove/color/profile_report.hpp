#pragma once

#include "vove/color/pdf_paint.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace vove::color {

enum class SourceProfile : char {
    unavailable = 'u', absent = 'a', embedded = 'i', fallback = 'f', approximate = 'p',
    // A PDF page can use independent input profiles without a document-wide assignment.
    per_object = 'o',
};
enum class OutputProfile : char {
    none = '-', document = 'd', page = 'p', condition = 'c', unavailable = 'u',
};

struct PdfPaint {
    unsigned int vectors{};
    unsigned int images{};
    char kind{'-'};
    bool page{};
    std::string vector_profiles{};
    std::string image_profiles{};
};

struct ProfileReport {
    SourceProfile source{SourceProfile::unavailable};
    std::string name{};
    std::string objects{}; // P2: shared by vector and image, listed once.
    OutputProfile output{OutputProfile::none};
    std::string destination{};
    PdfPaint paint{};
};

// Carry independent roles through the existing bounded UTF-8 IPC and cache field.
// Empty is reserved for deferred catalog metadata. Labels never determine a role.
inline constexpr std::size_t kProfileReportBytes = 256;

[[nodiscard]] inline std::string encode_profiles(const ProfileReport &report) {
    const bool pdf = report.source == SourceProfile::per_object;
    std::string value{pdf ? "P2" : "P1"};
    value.push_back(static_cast<char>(report.source));
    value.push_back(static_cast<char>(report.output));
    if (pdf) {
        value.push_back(report.paint.kind);
        value.push_back(report.paint.page ? 'p' : 'd');
        for (auto mask : {report.paint.vectors, report.paint.images})
            for (int shift : {8, 4, 0})
                value.push_back("0123456789abcdef"[(mask >> shift) & 15U]);
    }
    auto append = [&](const std::string &name, std::size_t limit) {
        value.push_back('\t');
        auto size = std::min(name.size(), limit);
        while (size && size < name.size() && (static_cast<unsigned char>(name[size]) & 0xc0) == 0x80)
            --size;
        for (char c : std::string_view{name}.substr(0, size))
            value.push_back(static_cast<unsigned char>(c) < 32U ? ' ' : c);
    };
    append(report.name, 96);
    append(report.destination, 96);
    if (pdf) {
        // Preserve the destination first; never present a clipped ICC name as complete.
        auto group = [&](const std::string &names, std::size_t reserved) {
            const auto room = kProfileReportBytes - value.size() - reserved - 1;
            if (names.size() <= room) append(names, room);
            else append("...", room);
        };
        group(report.objects, 8);
        group(report.paint.vector_profiles, 4);
        group(report.paint.image_profiles, 0);
    } else {
        append(report.objects, kProfileReportBytes - value.size() - 1);
    }
    return value;
}

[[nodiscard]] inline ProfileReport decode_profiles(std::string_view value) {
    if (value.size() < 7 || value.size() > kProfileReportBytes || value.find('\0') != value.npos)
        return {};
    const bool pdf = value.starts_with("P2o");
    if (!value.starts_with("P1") && !pdf) return {};
    ProfileReport result;
    result.source = static_cast<SourceProfile>(value[2]);
    result.output = static_cast<OutputProfile>(value[3]);
    value.remove_prefix(4);
    if (pdf) {
        if (value.size() < 13 || (value[0] != '-' && value[0] != 'X' && value[0] != 'A') ||
            (value[1] != 'p' && value[1] != 'd')) return {};
        result.paint.kind = value[0];
        result.paint.page = value[1] == 'p';
        value.remove_prefix(2);
        for (auto *mask : {&result.paint.vectors, &result.paint.images}) {
            for (char c : value.substr(0, 3)) {
                if (c >= '0' && c <= '9') *mask = *mask * 16U + static_cast<unsigned>(c - '0');
                else if (c >= 'a' && c <= 'f') *mask = *mask * 16U + static_cast<unsigned>(c - 'a') + 10U;
                else return {};
            }
            value.remove_prefix(3);
        }
    }
    if (!value.starts_with('\t')) return {};
    value.remove_prefix(1);
    const auto a = value.find('\t');
    if (a == value.npos) return {};
    const auto b = value.find('\t', a + 1);
    if (b == value.npos) return {};
    result.name = value.substr(0, a);
    result.destination = value.substr(a + 1, b - a - 1);
    value.remove_prefix(b + 1);
    if (pdf) {
        const auto c = value.find('\t');
        if (c == value.npos) return {};
        const auto d = value.find('\t', c + 1);
        if (d == value.npos || value.find('\t', d + 1) != value.npos) return {};
        result.objects = value.substr(0, c);
        result.paint.vector_profiles = value.substr(c + 1, d - c - 1);
        result.paint.image_profiles = value.substr(d + 1);
    } else {
        if (value.find('\t') != value.npos) return {};
        result.objects = value;
    }
    switch (result.source) {
    case SourceProfile::embedded:
    case SourceProfile::fallback:
        if (result.name.empty()) return {};
        break;
    case SourceProfile::unavailable:
    case SourceProfile::absent:
    case SourceProfile::approximate:
    case SourceProfile::per_object:
        if (!result.name.empty()) return {};
        break;
    default: return {};
    }
    switch (result.output) {
    case OutputProfile::none:
    case OutputProfile::unavailable:
        if (!result.destination.empty()) return {};
        break;
    case OutputProfile::document:
    case OutputProfile::page:
    case OutputProfile::condition:
        if (result.destination.empty()) return {};
        break;
    default: return {};
    }
    return result;
}

} // namespace vove::color
