#pragma once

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

struct ProfileReport {
    SourceProfile source{SourceProfile::unavailable};
    std::string name{};
    std::string objects{};
    OutputProfile output{OutputProfile::none};
    std::string destination{};
};

// Carry independent roles through the existing bounded UTF-8 IPC and cache field.
// Empty is reserved for deferred catalog metadata. Labels never determine a role.
inline constexpr std::size_t kProfileReportBytes = 256;

[[nodiscard]] inline std::string encode_profiles(const ProfileReport &report) {
    std::string value{"P1"};
    value.push_back(static_cast<char>(report.source));
    value.push_back(static_cast<char>(report.output));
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
    append(report.objects, kProfileReportBytes - value.size() - 1);
    return value;
}

[[nodiscard]] inline ProfileReport decode_profiles(std::string_view value) {
    if (value.size() < 7 || value.size() > kProfileReportBytes || !value.starts_with("P1") ||
        value[4] != '\t' || value.find('\0') != value.npos)
        return {};
    ProfileReport result;
    result.source = static_cast<SourceProfile>(value[2]);
    result.output = static_cast<OutputProfile>(value[3]);
    value.remove_prefix(5);
    const auto a = value.find('\t');
    if (a == value.npos) return {};
    const auto b = value.find('\t', a + 1);
    if (b == value.npos || value.find('\t', b + 1) != value.npos) return {};
    result.name = value.substr(0, a);
    result.destination = value.substr(a + 1, b - a - 1);
    result.objects = value.substr(b + 1);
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
