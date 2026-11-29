#include "core/optimization/profiles.hpp"

#include <algorithm>
#include <cctype>

namespace unifierram::optimization {
namespace {

[[nodiscard]] std::string ToLowerAscii(std::string_view input) {
    std::string out(input);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

}  // namespace

ProfileManager::ProfileManager() {
    presets_.push_back(BuildPreset(WorkloadProfileKind::Balanced));
    presets_.push_back(BuildPreset(WorkloadProfileKind::Gaming));
    presets_.push_back(BuildPreset(WorkloadProfileKind::Productivity));
    presets_.push_back(BuildPreset(WorkloadProfileKind::AI));
}

const std::vector<WorkloadProfile>& ProfileManager::AllProfiles() const noexcept {
    return presets_;
}

const WorkloadProfile& ProfileManager::ActiveProfile() const noexcept {
    for (const auto& profile : presets_) {
        if (profile.kind == activeKind_) {
            return profile;
        }
    }
    return presets_.front();
}

bool ProfileManager::SetActiveProfile(WorkloadProfileKind kind) noexcept {
    for (const auto& profile : presets_) {
        if (profile.kind == kind) {
            activeKind_ = kind;
            return true;
        }
    }
    return false;
}

bool ProfileManager::SetActiveProfileByName(std::string_view name) noexcept {
    const auto parsed = ParseKind(name);
    if (!parsed.has_value()) {
        return false;
    }
    return SetActiveProfile(*parsed);
}

std::optional<WorkloadProfileKind> ProfileManager::ParseKind(std::string_view name) noexcept {
    const std::string lower = ToLowerAscii(name);
    if (lower == "balanced") {
        return WorkloadProfileKind::Balanced;
    }
    if (lower == "gaming") {
        return WorkloadProfileKind::Gaming;
    }
    if (lower == "productivity") {
        return WorkloadProfileKind::Productivity;
    }
    if (lower == "ai") {
        return WorkloadProfileKind::AI;
    }
    return std::nullopt;
}

WorkloadProfile ProfileManager::BuildPreset(WorkloadProfileKind kind) {
    WorkloadProfile profile{};
    profile.kind = kind;
    profile.name = ToString(kind);

    switch (kind) {
        case WorkloadProfileKind::Gaming:
            profile.description =
                "Minimizes frame-time jitter; avoids cross-segment fallback churn under pressure";
            profile.pressureThresholds.warningUsageRatio = 0.78;
            profile.pressureThresholds.criticalUsageRatio = 0.88;
            profile.pressureThresholds.clearWarningUsageRatio = 0.70;
            profile.pressureThresholds.clearCriticalUsageRatio = 0.80;
            profile.pressureThresholds.warningDwellTime = std::chrono::seconds(3);
            profile.pressureThresholds.criticalDwellTime = std::chrono::seconds(2);
            profile.safetyConfig.maxSingleAllocationBytes = 128ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.maxTotalManagedBytes = 256ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.minAvailableSystemRamBytes = 768ULL * 1024ULL * 1024ULL;
            profile.allowDiscreteNonLocalFallback = false;
            break;

        case WorkloadProfileKind::Productivity:
            profile.description =
                "Favors stable multitasking headroom across browser, IDE, and creative workloads";
            profile.pressureThresholds.warningUsageRatio = 0.82;
            profile.pressureThresholds.criticalUsageRatio = 0.92;
            profile.pressureThresholds.clearWarningUsageRatio = 0.74;
            profile.pressureThresholds.clearCriticalUsageRatio = 0.84;
            profile.safetyConfig.maxSingleAllocationBytes = 128ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.maxTotalManagedBytes = 384ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.minAvailableSystemRamBytes = 640ULL * 1024ULL * 1024ULL;
            profile.allowDiscreteNonLocalFallback = true;
            break;

        case WorkloadProfileKind::AI:
            profile.description =
                "Guards host RAM for large compute buffers while prioritizing buffer pool reuse";
            profile.pressureThresholds.warningUsageRatio = 0.80;
            profile.pressureThresholds.criticalUsageRatio = 0.90;
            profile.pressureThresholds.clearWarningUsageRatio = 0.72;
            profile.pressureThresholds.clearCriticalUsageRatio = 0.82;
            profile.pressureThresholds.criticalLowSystemRamAvailableRatio = 0.15;
            profile.pressureThresholds.criticalLowSystemRamAvailableBytes =
                1536ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.maxSingleAllocationBytes = 256ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.maxTotalManagedBytes = 512ULL * 1024ULL * 1024ULL;
            profile.safetyConfig.minAvailableSystemRamBytes = 1024ULL * 1024ULL * 1024ULL;
            profile.allowDiscreteNonLocalFallback = true;
            break;

        case WorkloadProfileKind::Balanced:
        default:
            profile.description =
                "Default README thresholds with conservative reuse-first advisory recommendations";
            profile.pressureThresholds = memory::PressureThresholds{};
            profile.safetyConfig = safety::SafetyControllerConfig{};
            profile.allowDiscreteNonLocalFallback = true;
            break;
    }

    return profile;
}

}  // namespace unifierram::optimization
