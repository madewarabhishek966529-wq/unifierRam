#pragma once

#include "core/memory/pressure_detector.hpp"
#include "core/safety/safety_controller.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace unifierram::optimization {

enum class WorkloadProfileKind {
    Balanced,
    Gaming,
    Productivity,
    AI
};

struct WorkloadProfile {
    WorkloadProfileKind kind{WorkloadProfileKind::Balanced};
    std::string name;
    std::string description;
    memory::PressureThresholds pressureThresholds{};
    safety::SafetyControllerConfig safetyConfig{};
    bool allowDiscreteNonLocalFallback{false};
};

/// Manages preset workload profiles (Balanced, Gaming, Productivity, AI).
class ProfileManager {
public:
    ProfileManager();

    [[nodiscard]] const std::vector<WorkloadProfile>& AllProfiles() const noexcept;
    [[nodiscard]] const WorkloadProfile& ActiveProfile() const noexcept;

    [[nodiscard]] bool SetActiveProfile(WorkloadProfileKind kind) noexcept;
    [[nodiscard]] bool SetActiveProfileByName(std::string_view name) noexcept;

    [[nodiscard]] static WorkloadProfile BuildPreset(WorkloadProfileKind kind);
    [[nodiscard]] static std::optional<WorkloadProfileKind> ParseKind(std::string_view name) noexcept;

private:
    std::vector<WorkloadProfile> presets_;
    WorkloadProfileKind activeKind_{WorkloadProfileKind::Balanced};
};

[[nodiscard]] inline const char* ToString(WorkloadProfileKind kind) noexcept {
    switch (kind) {
        case WorkloadProfileKind::Gaming:
            return "Gaming";
        case WorkloadProfileKind::Productivity:
            return "Productivity";
        case WorkloadProfileKind::AI:
            return "AI";
        case WorkloadProfileKind::Balanced:
        default:
            return "Balanced";
    }
}

}  // namespace unifierram::optimization
