#pragma once

#include "core/hardware/hardware_types.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace unifierram::monitoring {

struct TelemetrySnapshot {
    std::uint64_t sequenceId{0};
    std::chrono::steady_clock::time_point capturedAtSteady{};
    std::chrono::system_clock::time_point capturedAtUtc{};
    hardware::SystemMemorySnapshot systemMemory{};
    std::vector<hardware::AdapterMemorySample> adapters{};
    std::vector<std::string> warnings{};

    /// Returns true if capturedAtSteady <= now and (now - capturedAtSteady) <= maxAge.
    [[nodiscard]] bool IsFreshAt(
        std::chrono::steady_clock::time_point now,
        std::chrono::milliseconds maxAge) const noexcept {
        if (capturedAtSteady > now) {
            return false;
        }
        return (now - capturedAtSteady) <= maxAge;
    }
};

}  // namespace unifierram::monitoring
