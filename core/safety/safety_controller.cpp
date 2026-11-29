#include "core/safety/safety_controller.hpp"

#include "core/safety/com_utils.hpp"

#include <algorithm>

namespace unifierram::safety {

SafetyController::SafetyController(SafetyControllerConfig config) : config_(config) {
    if (config_.maxSingleAllocationBytes == 0) {
        config_.maxSingleAllocationBytes = kMaxSingleExperimentAllocationBytes;
    }
    if (config_.maxTotalManagedBytes < config_.maxSingleAllocationBytes) {
        config_.maxTotalManagedBytes = config_.maxSingleAllocationBytes;
    }
    if (config_.fenceWaitTimeout.count() <= 0) {
        config_.fenceWaitTimeout = std::chrono::seconds(5);
    }
}

SafetyDecision SafetyController::EvaluateAllocationRequest(
    std::uint64_t requestedBytes,
    const hardware::SystemMemorySnapshot& systemMemory,
    const memory::AdapterPressureEvaluation* pressure) const {
    std::scoped_lock lock(mutex_);

    if (inFallbackMode_) {
        return SafetyDecision{false, "Safety controller in fallback mode: " + fallbackReason_};
    }
    if (requestedBytes == 0) {
        return SafetyDecision{false, "Allocation size must be greater than zero"};
    }
    if (requestedBytes > config_.maxSingleAllocationBytes) {
        return SafetyDecision{
            false,
            "Requested allocation " + FormatBytes(requestedBytes) +
                " exceeds single-allocation ceiling " +
                FormatBytes(config_.maxSingleAllocationBytes)};
    }
    if (requestedBytes > (config_.maxTotalManagedBytes - activeManagedBytes_)) {
        return SafetyDecision{
            false,
            "Requested allocation would exceed total managed ceiling " +
                FormatBytes(config_.maxTotalManagedBytes)};
    }
    if (!systemMemory.valid) {
        return SafetyDecision{false, "System physical memory telemetry is invalid"};
    }
    if (systemMemory.availablePhysicalBytes < config_.minAvailableSystemRamBytes) {
        return SafetyDecision{
            false,
            "Available system RAM (" + FormatBytes(systemMemory.availablePhysicalBytes) +
                ") is below minimum safety floor (" +
                FormatBytes(config_.minAvailableSystemRamBytes) + ")"};
    }
    if (pressure != nullptr && pressure->systemRamCriticallyLow) {
        return SafetyDecision{
            false,
            "Pressure detector flagged system RAM critically low; new allocation blocked"};
    }

    return SafetyDecision{true, "Within safety ceilings and memory headroom"};
}

SafetyDecision SafetyController::TryReserve(
    std::uint64_t requestedBytes,
    const hardware::SystemMemorySnapshot& systemMemory,
    const memory::AdapterPressureEvaluation* pressure) {
    std::scoped_lock lock(mutex_);

    if (inFallbackMode_) {
        return SafetyDecision{false, "Safety controller in fallback mode: " + fallbackReason_};
    }
    if (requestedBytes == 0 || requestedBytes > config_.maxSingleAllocationBytes) {
        return SafetyDecision{false, "Requested allocation outside single-allocation bounds"};
    }
    if (requestedBytes > (config_.maxTotalManagedBytes - activeManagedBytes_)) {
        return SafetyDecision{false, "Requested allocation exceeds total managed ceiling"};
    }
    if (!systemMemory.valid ||
        systemMemory.availablePhysicalBytes < config_.minAvailableSystemRamBytes) {
        return SafetyDecision{false, "Insufficient available system RAM for safe reservation"};
    }
    if (pressure != nullptr && pressure->systemRamCriticallyLow) {
        return SafetyDecision{false, "System RAM critically low; reservation denied"};
    }

    activeManagedBytes_ += requestedBytes;
    return SafetyDecision{true, "Reserved safely"};
}

void SafetyController::ReleaseReservation(std::uint64_t bytes) noexcept {
    std::scoped_lock lock(mutex_);
    activeManagedBytes_ -= std::min(bytes, activeManagedBytes_);
}

void SafetyController::TriggerFallback(std::string reason) {
    std::scoped_lock lock(mutex_);
    inFallbackMode_ = true;
    fallbackReason_ = reason.empty() ? "Unspecified safety fallback" : std::move(reason);
}

void SafetyController::ClearFallback() {
    std::scoped_lock lock(mutex_);
    inFallbackMode_ = false;
    fallbackReason_.clear();
}

bool SafetyController::IsInFallbackMode() const noexcept {
    std::scoped_lock lock(mutex_);
    return inFallbackMode_;
}

std::string SafetyController::FallbackReason() const {
    std::scoped_lock lock(mutex_);
    return fallbackReason_;
}

std::uint64_t SafetyController::ActiveManagedBytes() const noexcept {
    std::scoped_lock lock(mutex_);
    return activeManagedBytes_;
}

const SafetyControllerConfig& SafetyController::Config() const noexcept {
    return config_;
}

}  // namespace unifierram::safety
