#include "core/memory/policy_engine.hpp"

namespace unifierram::memory {

PolicyRecommendation PolicyEngine::Recommend(
    const hardware::AdapterMemorySample& adapter,
    const hardware::SystemMemorySnapshot& systemMemory,
    const AdapterPressureEvaluation& pressure) const {
    PolicyRecommendation rec{};
    rec.adapterIndex = adapter.adapterIndex;
    rec.luid = adapter.luid;
    rec.pressureLevel = pressure.level;
    rec.advisoryOnly = true;

    if (pressure.validity != TelemetryValidity::Valid || !systemMemory.valid) {
        rec.primaryAction = RecommendationAction::None;
        rec.allowSharedMemoryIncrease = false;
        rec.reason = "No-op fallback: " +
                     (!systemMemory.valid ? std::string("system memory telemetry invalid")
                                          : pressure.reason);
        return rec;
    }

    const auto archTopology = adapter.d3d12Architecture.Classify();

    if (pressure.systemRamCriticallyLow || pressure.systemCommitCriticallyLow) {
        const std::string hostConstraint =
            pressure.systemRamCriticallyLow
                ? "system available RAM is critically low"
                : "system commit headroom is critically low";
        rec.allowSharedMemoryIncrease = false;
        if (pressure.level == PressureLevel::Critical) {
            rec.primaryAction = RecommendationAction::ReleaseUnusedResources;
            rec.reason = pressure.reason + "; " + hostConstraint +
                         " so shared-memory growth is disabled; release unused owned resources";
        } else if (pressure.level == PressureLevel::Warning) {
            rec.primaryAction = RecommendationAction::ReuseOwnedResources;
            rec.reason = pressure.reason + "; " + hostConstraint +
                         " so shared-memory growth is disabled; prefer reusing owned resources";
        } else {
            rec.primaryAction = RecommendationAction::AvoidSharedMemoryGrowth;
            rec.reason =
                "Host memory constrained (" + hostConstraint +
                "); prohibit increasing shared-memory allocations";
        }
        return rec;
    }

    if (pressure.level == PressureLevel::Critical) {
        rec.primaryAction = RecommendationAction::ReleaseUnusedResources;
        rec.allowSharedMemoryIncrease = false;
        rec.reason = pressure.reason +
                     "; prioritize releasing or reusing owned resources before cross-segment moves";
        return rec;
    }

    if (pressure.level == PressureLevel::Warning) {
        rec.primaryAction = RecommendationAction::ReuseOwnedResources;
        const bool nonUmaWithNonLocalHeadroom =
            archTopology == hardware::ArchitectureTopology::DiscreteOrNonUma &&
            adapter.nonLocalSegment.UsageRatio().has_value() &&
            *adapter.nonLocalSegment.UsageRatio() < 0.70;
        rec.allowSharedMemoryIncrease = nonUmaWithNonLocalHeadroom;
        rec.reason = pressure.reason +
                     "; prefer reusing or trimming owned resources first" +
                     (nonUmaWithNonLocalHeadroom
                          ? " (discrete non-local fallback permitted only if benchmarked)"
                          : " (shared-memory growth not recommended)");
        return rec;
    }

    rec.primaryAction = RecommendationAction::None;
    rec.allowSharedMemoryIncrease = false;
    rec.reason = pressure.reason + " (" +
                 std::string(hardware::ToString(archTopology)) + ")";
    return rec;
}

}  // namespace unifierram::memory
