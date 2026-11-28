#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

namespace unifierram::safety {

/// Lower bound on background telemetry interval to prevent busy-wait loops.
inline constexpr std::chrono::milliseconds kMinSamplingInterval{100};

/// Default background monitoring interval specified by the README architecture.
inline constexpr std::chrono::milliseconds kDefaultSamplingInterval{1000};

/// Upper bound on background telemetry interval to avoid unresponsive dashboards.
inline constexpr std::chrono::milliseconds kMaxSamplingInterval{60000};

/// Default bounded capacity for retained telemetry snapshots (1 hour at 1 Hz).
inline constexpr std::size_t kDefaultTelemetryCapacity = 3600;

/// Hard upper bound on telemetry ring-buffer retention.
inline constexpr std::size_t kMaxTelemetryCapacity = 86400;

/// Defensive cap on enumerated adapters for validation.
inline constexpr std::size_t kMaxAdapters = 64;

/// Conservative allocation ceiling for future controlled D3D12 experiments.
inline constexpr std::uint64_t kMaxSingleExperimentAllocationBytes = 256ULL * 1024ULL * 1024ULL;

/// Clamps a requested telemetry interval into [kMinSamplingInterval, kMaxSamplingInterval].
[[nodiscard]] std::chrono::milliseconds ClampSamplingInterval(
    std::chrono::milliseconds requested) noexcept;

/// Clamps a requested ring-buffer capacity into [1, kMaxTelemetryCapacity].
[[nodiscard]] std::size_t ClampTelemetryCapacity(std::size_t requested) noexcept;

/// Validates that an adapter index does not exceed defensive limits.
[[nodiscard]] bool IsValidAdapterIndex(std::uint32_t index, std::size_t adapterCount) noexcept;

/// Checks whether a proposed allocation stays within safety ceilings (> 0 and <= ceilingBytes).
[[nodiscard]] bool IsAllocationSizeWithinCeiling(
    std::uint64_t bytes,
    std::uint64_t ceilingBytes = kMaxSingleExperimentAllocationBytes) noexcept;

struct SafetyDecision {
    bool safeToProceed{false};
    std::string reason;
};

}  // namespace unifierram::safety
