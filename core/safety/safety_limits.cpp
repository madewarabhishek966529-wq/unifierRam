#include "core/safety/safety_limits.hpp"

#include <algorithm>

namespace unifierram::safety {

std::chrono::milliseconds ClampSamplingInterval(
    std::chrono::milliseconds requested) noexcept {
    return std::clamp(requested, kMinSamplingInterval, kMaxSamplingInterval);
}

std::size_t ClampTelemetryCapacity(std::size_t requested) noexcept {
    return std::clamp<std::size_t>(requested, 1, kMaxTelemetryCapacity);
}

bool IsValidAdapterIndex(std::uint32_t index, std::size_t adapterCount) noexcept {
    return index < adapterCount && index < kMaxAdapters;
}

bool IsAllocationSizeWithinCeiling(
    std::uint64_t bytes,
    std::uint64_t ceilingBytes) noexcept {
    return bytes > 0 && bytes <= ceilingBytes;
}

}  // namespace unifierram::safety
