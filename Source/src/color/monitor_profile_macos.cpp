#include "vove/color/monitor_profile.h"
#include "vove/color/color_transform.h"
#include "../platform/posix/cf_ref.hpp"

#include <CoreGraphics/CoreGraphics.h>
#include <charconv>
#include <cstdint>
#include <cstring>

namespace vove::color {

std::vector<std::byte> load_monitor_icc(const std::string_view key) {
    CGDirectDisplayID display{};
    if (key.empty()) {
        display = CGMainDisplayID();
    } else {
        const auto end = key.data() + key.size();
        const auto parsed = std::from_chars(key.data(), end, display);
        if (parsed.ec != std::errc{} || parsed.ptr != end) return {};
    }
    if (display == kCGNullDirectDisplay || !CGDisplayIsActive(display)) return {};
    const platform::CFRef<CGColorSpaceRef> space(CGDisplayCopyColorSpace(display));
    if (!space || CGColorSpaceGetModel(space.get()) != kCGColorSpaceModelRGB) return {};
    const platform::CFRef<CFDataRef> data(CGColorSpaceCopyICCData(space.get()));
    if (!data) return {};
    const auto length = CFDataGetLength(data.get());
    if (length < 128 || static_cast<std::size_t>(length) > kMaximumIccProfileBytes) return {};
    const auto *raw = CFDataGetBytePtr(data.get());
    if (!raw || std::memcmp(raw + 36, "acsp", 4) != 0) return {};
    std::uint32_t declared{};
    std::memcpy(&declared, raw, sizeof(declared));
    declared = CFSwapInt32BigToHost(declared);
    if (declared < 128 || declared > static_cast<std::size_t>(length)) return {};
    const auto *bytes = reinterpret_cast<const std::byte *>(raw);
    return {bytes, bytes + length};
}

std::vector<std::byte> load_primary_monitor_icc() { return load_monitor_icc({}); }

} // namespace vove::color
