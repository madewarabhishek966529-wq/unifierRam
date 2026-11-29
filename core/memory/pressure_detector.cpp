#include "core/memory/pressure_detector.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace unifierram::memory {
namespace {

using TimePoint = std::chrono::steady_clock::time_point;

[[nodiscard]] bool CheckSustainedDwell(
    std::optional<TimePoint>& since,
    bool conditionMet,
    TimePoint sampleTime,
    std::chrono::milliseconds dwellRequired) noexcept {
    if (!conditionMet) {
        since.reset();
        return false;
    }
    if (!since.has_value()) {
        since = sampleTime;
    }
    return (sampleTime - *since) >= dwellRequired;
}

void ResetEscalationTimers(
    std::optional<TimePoint>& aboveWarningSince,
    std::optional<TimePoint>& aboveCriticalSince) noexcept {
    aboveWarningSince.reset();
    aboveCriticalSince.reset();
}

void ResetClearTimers(
    std::optional<TimePoint>& belowClearWarningSince,
    std::optional<TimePoint>& belowClearCriticalSince) noexcept {
    belowClearWarningSince.reset();
    belowClearCriticalSince.reset();
}

[[nodiscard]] std::string FormatPercent(double ratio) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << (ratio * 100.0) << "%";
    return oss.str();
}

}  // namespace

PressureDetector::PressureDetector(PressureThresholds thresholds)
    : thresholds_(thresholds) {}

const PressureThresholds& PressureDetector::Thresholds() const noexcept {
    return thresholds_;
}

void PressureDetector::Reset() noexcept {
    states_.clear();
}

bool PressureDetector::IsSystemRamCriticallyLow(
    const hardware::SystemMemorySnapshot& systemMemory) const noexcept {
    if (!systemMemory.valid) {
        return false;
    }
    if (systemMemory.availablePhysicalBytes <= thresholds_.criticalLowSystemRamAvailableBytes) {
        return true;
    }
    const auto ratio = systemMemory.AvailablePhysicalRatio();
    return ratio.has_value() && *ratio <= thresholds_.criticalLowSystemRamAvailableRatio;
}

bool PressureDetector::IsSystemCommitCriticallyLow(
    const hardware::SystemMemorySnapshot& systemMemory) const noexcept {
    if (!systemMemory.valid) {
        return false;
    }
    const auto commitRatio = systemMemory.AvailableCommitRatio();
    return commitRatio.has_value() && *commitRatio <= thresholds_.criticalLowCommitAvailableRatio;
}

PressureDetector::AdapterState& PressureDetector::GetOrCreateState(
    const hardware::AdapterMemorySample& adapter) {
    const AdapterStateKey key{
        adapter.luid,
        (adapter.luid.lowPart == 0 && adapter.luid.highPart == 0) ? adapter.adapterIndex : 0u};

    const auto it = std::find_if(
        states_.begin(),
        states_.end(),
        [&](const AdapterState& entry) { return entry.key == key; });
    if (it != states_.end()) {
        return *it;
    }

    states_.push_back(AdapterState{key});
    return states_.back();
}

AdapterPressureEvaluation PressureDetector::EvaluateAdapter(
    const hardware::AdapterMemorySample& adapter,
    const hardware::SystemMemorySnapshot& systemMemory,
    TimePoint capturedAtSteady,
    TimePoint evaluationNowSteady) {
    AdapterPressureEvaluation result{};
    result.adapterIndex = adapter.adapterIndex;
    result.luid = adapter.luid;
    result.description = adapter.description;
    result.localUsageRatio = adapter.localSegment.UsageRatio();
    result.systemRamCriticallyLow = IsSystemRamCriticallyLow(systemMemory);
    result.systemCommitCriticallyLow = IsSystemCommitCriticallyLow(systemMemory);

    AdapterState& state = GetOrCreateState(adapter);

    if (capturedAtSteady > evaluationNowSteady ||
        (evaluationNowSteady - capturedAtSteady) > thresholds_.maxTelemetryAge) {
        ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);
        ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
        state.level = PressureLevel::Unknown;
        result.validity = TelemetryValidity::Stale;
        result.level = state.level;
        result.reason = "Telemetry sample is stale or ahead of evaluation clock; holding Unknown";
        return result;
    }

    if (state.lastSampleTime.has_value() && capturedAtSteady < *state.lastSampleTime) {
        ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);
        ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
        result.validity = TelemetryValidity::NonMonotonicTimestamp;
        result.level = state.level;
        result.reason = "Non-monotonic telemetry timestamp ignored; dwell timers reset";
        return result;
    }
    state.lastSampleTime = capturedAtSteady;

    if (!result.localUsageRatio.has_value()) {
        ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);
        ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
        state.level = PressureLevel::Unknown;
        result.validity = TelemetryValidity::InvalidOrUnsupported;
        result.level = state.level;
        result.reason =
            "Local DXGI memory budget is unsupported or zero; cannot assess GPU budget pressure";
        return result;
    }

    result.validity = TelemetryValidity::Valid;
    const double ratio = *result.localUsageRatio;
    const bool aboveWarning = ratio >= thresholds_.warningUsageRatio;
    const bool aboveCritical = ratio >= thresholds_.criticalUsageRatio;
    const bool belowClearWarning = ratio < thresholds_.clearWarningUsageRatio;
    const bool belowClearCritical = ratio < thresholds_.clearCriticalUsageRatio;

    if (state.level == PressureLevel::Unknown) {
        state.level = PressureLevel::Normal;
    }

    switch (state.level) {
        case PressureLevel::Normal: {
            ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
            const bool enterCritical = CheckSustainedDwell(
                state.aboveCriticalSince,
                aboveCritical,
                capturedAtSteady,
                thresholds_.criticalDwellTime);
            const bool enterWarning = CheckSustainedDwell(
                state.aboveWarningSince,
                aboveWarning,
                capturedAtSteady,
                thresholds_.warningDwellTime);

            if (enterCritical) {
                state.level = PressureLevel::Critical;
                ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);
                result.reason = "Escalated to Critical: local budget usage " +
                                FormatPercent(ratio) + " sustained >= " +
                                FormatPercent(thresholds_.criticalUsageRatio);
            } else if (enterWarning) {
                state.level = PressureLevel::Warning;
                state.aboveWarningSince.reset();
                result.reason = "Escalated to Warning: local budget usage " +
                                FormatPercent(ratio) + " sustained >= " +
                                FormatPercent(thresholds_.warningUsageRatio);
            } else if (aboveWarning) {
                result.reason = "Local budget usage " + FormatPercent(ratio) +
                                " above threshold; awaiting dwell window before escalating";
            } else {
                result.reason = "Local budget usage " + FormatPercent(ratio) + " within normal range";
            }
            break;
        }

        case PressureLevel::Warning: {
            state.aboveWarningSince.reset();
            state.belowClearCriticalSince.reset();

            const bool enterCritical = CheckSustainedDwell(
                state.aboveCriticalSince,
                aboveCritical,
                capturedAtSteady,
                thresholds_.criticalDwellTime);
            const bool clearWarning = CheckSustainedDwell(
                state.belowClearWarningSince,
                belowClearWarning,
                capturedAtSteady,
                thresholds_.clearWarningDwellTime);

            if (enterCritical) {
                state.level = PressureLevel::Critical;
                ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);
                ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
                result.reason = "Escalated Warning -> Critical: local budget usage " +
                                FormatPercent(ratio) + " sustained >= " +
                                FormatPercent(thresholds_.criticalUsageRatio);
            } else if (clearWarning) {
                state.level = PressureLevel::Normal;
                ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);
                ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
                result.reason = "Cleared Warning -> Normal: local budget usage " +
                                FormatPercent(ratio) + " sustained < " +
                                FormatPercent(thresholds_.clearWarningUsageRatio);
            } else {
                result.reason = "Sustained Warning state (local usage " + FormatPercent(ratio) + ")";
            }
            break;
        }

        case PressureLevel::Critical: {
            ResetEscalationTimers(state.aboveWarningSince, state.aboveCriticalSince);

            const bool clearCritical = CheckSustainedDwell(
                state.belowClearCriticalSince,
                belowClearCritical,
                capturedAtSteady,
                thresholds_.clearCriticalDwellTime);
            const bool clearWarning = CheckSustainedDwell(
                state.belowClearWarningSince,
                belowClearWarning,
                capturedAtSteady,
                thresholds_.clearWarningDwellTime);

            if (clearWarning) {
                state.level = PressureLevel::Normal;
                ResetClearTimers(state.belowClearWarningSince, state.belowClearCriticalSince);
                result.reason = "Cleared Critical -> Normal: local budget usage " +
                                FormatPercent(ratio) + " sustained < " +
                                FormatPercent(thresholds_.clearWarningUsageRatio);
            } else if (clearCritical) {
                state.level = PressureLevel::Warning;
                state.belowClearCriticalSince.reset();
                result.reason = "De-escalated Critical -> Warning: local budget usage " +
                                FormatPercent(ratio) + " sustained < " +
                                FormatPercent(thresholds_.clearCriticalUsageRatio);
            } else {
                result.reason = "Sustained Critical state (local usage " + FormatPercent(ratio) + ")";
            }
            break;
        }

        case PressureLevel::Unknown:
        default:
            break;
    }

    result.level = state.level;
    return result;
}

std::vector<AdapterPressureEvaluation> PressureDetector::EvaluateSnapshot(
    const monitoring::TelemetrySnapshot& snapshot,
    TimePoint evaluationNowSteady) {
    std::vector<AdapterPressureEvaluation> evaluations;
    evaluations.reserve(snapshot.adapters.size());
    for (const auto& adapter : snapshot.adapters) {
        evaluations.push_back(EvaluateAdapter(
            adapter,
            snapshot.systemMemory,
            snapshot.capturedAtSteady,
            evaluationNowSteady));
    }
    return evaluations;
}

}  // namespace unifierram::memory
