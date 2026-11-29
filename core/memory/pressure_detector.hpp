#pragma once

#include "core/hardware/hardware_types.hpp"
#include "core/monitoring/telemetry_types.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace unifierram::memory {

enum class PressureLevel {
    Unknown,
    Normal,
    Warning,
    Critical
};

enum class TelemetryValidity {
    Valid,
    Stale,
    InvalidOrUnsupported,
    NonMonotonicTimestamp
};

/// Tunable starting thresholds from README.md (not universal hardware truths).
struct PressureThresholds {
    double warningUsageRatio{0.80};
    double criticalUsageRatio{0.90};
    double clearWarningUsageRatio{0.72};
    double clearCriticalUsageRatio{0.82};

    std::chrono::milliseconds warningDwellTime{std::chrono::seconds(5)};
    std::chrono::milliseconds criticalDwellTime{std::chrono::seconds(3)};
    std::chrono::milliseconds clearWarningDwellTime{std::chrono::seconds(10)};
    std::chrono::milliseconds clearCriticalDwellTime{std::chrono::seconds(10)};
    std::chrono::milliseconds maxTelemetryAge{std::chrono::seconds(5)};

    double criticalLowSystemRamAvailableRatio{0.10};
    std::uint64_t criticalLowSystemRamAvailableBytes{1024ULL * 1024ULL * 1024ULL};
    double criticalLowCommitAvailableRatio{0.10};
};

struct AdapterPressureEvaluation {
    std::uint32_t adapterIndex{0};
    hardware::AdapterLuid luid{};
    std::string description;
    PressureLevel level{PressureLevel::Unknown};
    TelemetryValidity validity{TelemetryValidity::InvalidOrUnsupported};
    std::optional<double> localUsageRatio;
    bool systemRamCriticallyLow{false};
    bool systemCommitCriticallyLow{false};
    std::string reason;
};

/// Deterministic stateful pressure detector with hysteresis and minimum dwell timers.
class PressureDetector {
public:
    explicit PressureDetector(PressureThresholds thresholds = {});

    [[nodiscard]] AdapterPressureEvaluation EvaluateAdapter(
        const hardware::AdapterMemorySample& adapter,
        const hardware::SystemMemorySnapshot& systemMemory,
        std::chrono::steady_clock::time_point capturedAtSteady,
        std::chrono::steady_clock::time_point evaluationNowSteady);

    [[nodiscard]] std::vector<AdapterPressureEvaluation> EvaluateSnapshot(
        const monitoring::TelemetrySnapshot& snapshot,
        std::chrono::steady_clock::time_point evaluationNowSteady);

    [[nodiscard]] const PressureThresholds& Thresholds() const noexcept;

    void Reset() noexcept;

private:
    using TimePoint = std::chrono::steady_clock::time_point;

    struct AdapterStateKey {
        hardware::AdapterLuid luid{};
        std::uint32_t fallbackIndex{0};

        bool operator==(const AdapterStateKey&) const noexcept = default;
    };

    struct AdapterState {
        AdapterStateKey key{};
        PressureLevel level{PressureLevel::Unknown};
        std::optional<TimePoint> lastSampleTime;
        std::optional<TimePoint> aboveWarningSince;
        std::optional<TimePoint> aboveCriticalSince;
        std::optional<TimePoint> belowClearWarningSince;
        std::optional<TimePoint> belowClearCriticalSince;
    };

    [[nodiscard]] AdapterState& GetOrCreateState(const hardware::AdapterMemorySample& adapter);
    [[nodiscard]] bool IsSystemRamCriticallyLow(
        const hardware::SystemMemorySnapshot& systemMemory) const noexcept;
    [[nodiscard]] bool IsSystemCommitCriticallyLow(
        const hardware::SystemMemorySnapshot& systemMemory) const noexcept;

    PressureThresholds thresholds_;
    std::vector<AdapterState> states_;
};

[[nodiscard]] inline const char* ToString(PressureLevel level) noexcept {
    switch (level) {
        case PressureLevel::Normal:
            return "Normal";
        case PressureLevel::Warning:
            return "Warning";
        case PressureLevel::Critical:
            return "Critical";
        case PressureLevel::Unknown:
        default:
            return "Unknown";
    }
}

[[nodiscard]] inline const char* ToString(TelemetryValidity validity) noexcept {
    switch (validity) {
        case TelemetryValidity::Valid:
            return "Valid";
        case TelemetryValidity::Stale:
            return "Stale";
        case TelemetryValidity::NonMonotonicTimestamp:
            return "NonMonotonicTimestamp";
        case TelemetryValidity::InvalidOrUnsupported:
        default:
            return "InvalidOrUnsupported";
    }
}

}  // namespace unifierram::memory
