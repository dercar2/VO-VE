#pragma once

#include <CoreFoundation/CoreFoundation.h>
#include <memory>
#include <type_traits>

namespace vove::platform {

struct ReleaseCF {
    void operator()(CFTypeRef object) const noexcept { CFRelease(object); }
};

template <typename T>
using CFRef = std::unique_ptr<std::remove_pointer_t<T>, ReleaseCF>;

} // namespace vove::platform
