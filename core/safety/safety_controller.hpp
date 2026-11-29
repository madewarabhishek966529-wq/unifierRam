#pragma once

#include "core/hardware/hardware_types.hpp"
#include "core/memory/pressure_detector.hpp"
#include "core/safety/safety_limits.hpp"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

namespace unifierram::safety {

struct SafetyControllerConfig {
    std::uint64_t maxSingleAllocationBytes{kMaxSingleExperimentAllocationBytes};
    std::uint64_t maxTotalManagedBytes{512ULL * 1024ULL * 1024ULL};
    std::chrono::milliseconds fenceWaitTimeout{std::chrono::seconds(5)};
    std::uint64_t minAvailableSystemRamBytes{512ULL * 1024ULL * 1024ULL};
    bool autoFallbackOnError{true};
};

/// Tracks active managed allocations, enforces ceilings/timeouts, and
/// provides reversible fallback state if hardware operations fail.
class SafetyController {
public:
    explicit SafetyController(SafetyControllerConfig config = {});

    [[nodiscard]] SafetyDecision EvaluateAllocationRequest(
        std::uint64_t requestedBytes,
        const hardware::SystemMemorySnapshot& systemMemory,
        const memory::AdapterPressureEvaluation* pressure = nullptr) const;

    /// Attempts to reserve allocation bytes under configured ceilings.
    [[nodiscard]] SafetyDecision TryReserve(
        std::uint64_t requestedBytes,
        const hardware::SystemMemorySnapshot& systemMemory,
        const memory::AdapterPressureEvaluation* pressure = nullptr);

    /// Releases previously reserved bytes safely (clamped to prevent underflow).
    void ReleaseReservation(std::uint64_t bytes) noexcept;

    void TriggerFallback(std::string reason);
    void ClearFallback();

    [[nodiscard]] bool IsInFallbackMode() const noexcept;
    [[nodiscard]] std::string FallbackReason() const;
    [[nodiscard]] std::uint64_t ActiveManagedBytes() const noexcept;
    [[nodiscard]] const SafetyControllerConfig& Config() const noexcept;

private:
    SafetyControllerConfig config_;
    mutable std::mutex mutex_;
    std::uint64_t activeManagedBytes_{0};
    bool inFallbackMode_{false};
    std::string fallbackReason_;
};

/// RAII guard that releases a SafetyController byte reservation on scope exit.
class ScopedSafetyReservation {
public:
    ScopedSafetyReservation(SafetyController& controller, std::uint64_t bytes) noexcept
        : controller_(&controller), bytes_(bytes) {}

    ~ScopedSafetyReservation() { Reset(); }

    ScopedSafetyReservation(const ScopedSafetyReservation&) = delete;
    ScopedSafetyReservation& operator=(const ScopedSafetyReservation&) = delete;

    ScopedSafetyReservation(ScopedSafetyReservation&& other) noexcept
        : controller_(other.controller_), bytes_(other.bytes_) {
        other.controller_ = nullptr;
        other.bytes_ = 0;
    }

    ScopedSafetyReservation& operator=(ScopedSafetyReservation&& other) noexcept {
        if (this != &other) {
            Reset();
            controller_ = other.controller_;
            bytes_ = other.bytes_;
            other.controller_ = nullptr;
            other.bytes_ = 0;
        }
        return *this;
    }

    void Reset() noexcept {
        if (controller_ != nullptr && bytes_ > 0) {
            controller_->ReleaseReservation(bytes_);
        }
        controller_ = nullptr;
        bytes_ = 0;
    }

private:
    SafetyController* controller_{nullptr};
    std::uint64_t bytes_{0};
};

}  // namespace unifierram::safety
