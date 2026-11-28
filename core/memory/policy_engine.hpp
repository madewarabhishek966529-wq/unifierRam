#pragma once

#include "core/hardware/hardware_types.hpp"
#include "core/memory/pressure_detector.hpp"

#include <cstdint>
#include <string>

namespace unifierram::memory {

enum class RecommendationAction {
    None,
    ReuseOwnedResources,
    ReleaseUnusedResources,
    AvoidSharedMemoryGrowth
};

struct PolicyRecommendation {
    std::uint32_t adapterIndex{0};
    hardware::AdapterLuid luid{};
    PressureLevel pressureLevel{PressureLevel::Unknown};
    RecommendationAction primaryAction{RecommendationAction::None};
    bool allowSharedMemoryIncrease{false};
    bool advisoryOnly{true};
    std::string reason;
};

/// Deterministic advisory policy engine that explains every recommendation
/// and refuses shared-memory growth when system available RAM is critically low.
class PolicyEngine {
public:
    [[nodiscard]] PolicyRecommendation Recommend(
        const hardware::AdapterMemorySample& adapter,
        const hardware::SystemMemorySnapshot& systemMemory,
        const AdapterPressureEvaluation& pressure) const;
};

[[nodiscard]] inline const char* ToString(RecommendationAction action) noexcept {
    switch (action) {
        case RecommendationAction::ReuseOwnedResources:
            return "ReuseOwnedResources";
        case RecommendationAction::ReleaseUnusedResources:
            return "ReleaseUnusedResources";
        case RecommendationAction::AvoidSharedMemoryGrowth:
            return "AvoidSharedMemoryGrowth";
        case RecommendationAction::None:
        default:
            return "None";
    }
}

}  // namespace unifierram::memory
