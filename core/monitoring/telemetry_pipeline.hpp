#pragma once

#include "core/monitoring/telemetry_types.hpp"
#include "core/safety/safety_limits.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

namespace unifierram::monitoring {

/// Thread-safe bounded ring buffer for retaining recent telemetry snapshots.
class BoundedTelemetryPipeline {
public:
    explicit BoundedTelemetryPipeline(
        std::size_t capacity = safety::kDefaultTelemetryCapacity);

    void Push(TelemetrySnapshot snapshot);

    [[nodiscard]] std::optional<TelemetrySnapshot> Latest() const;

    /// Returns up to maxCount most recent snapshots ordered oldest-to-newest.
    [[nodiscard]] std::vector<TelemetrySnapshot> Recent(std::size_t maxCount) const;

    [[nodiscard]] std::size_t Size() const noexcept;
    [[nodiscard]] std::size_t Capacity() const noexcept;
    [[nodiscard]] std::uint64_t DroppedCount() const noexcept;

    void Clear() noexcept;

private:
    std::size_t capacity_;
    mutable std::mutex mutex_;
    std::deque<TelemetrySnapshot> buffer_;
    std::uint64_t droppedCount_{0};
};

}  // namespace unifierram::monitoring
