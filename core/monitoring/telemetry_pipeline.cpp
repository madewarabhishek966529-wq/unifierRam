#include "core/monitoring/telemetry_pipeline.hpp"

#include <algorithm>

namespace unifierram::monitoring {

BoundedTelemetryPipeline::BoundedTelemetryPipeline(std::size_t capacity)
    : capacity_(safety::ClampTelemetryCapacity(capacity)) {}

void BoundedTelemetryPipeline::Push(TelemetrySnapshot snapshot) {
    std::scoped_lock lock(mutex_);
    if (buffer_.size() >= capacity_) {
        buffer_.pop_front();
        ++droppedCount_;
    }
    buffer_.push_back(std::move(snapshot));
}

std::optional<TelemetrySnapshot> BoundedTelemetryPipeline::Latest() const {
    std::scoped_lock lock(mutex_);
    if (buffer_.empty()) {
        return std::nullopt;
    }
    return buffer_.back();
}

std::vector<TelemetrySnapshot> BoundedTelemetryPipeline::Recent(std::size_t maxCount) const {
    std::scoped_lock lock(mutex_);
    if (buffer_.empty() || maxCount == 0) {
        return {};
    }

    const std::size_t count = std::min(maxCount, buffer_.size());
    const auto beginIt = buffer_.end() - static_cast<std::ptrdiff_t>(count);
    return std::vector<TelemetrySnapshot>(beginIt, buffer_.end());
}

std::size_t BoundedTelemetryPipeline::Size() const noexcept {
    std::scoped_lock lock(mutex_);
    return buffer_.size();
}

std::size_t BoundedTelemetryPipeline::Capacity() const noexcept {
    return capacity_;
}

std::uint64_t BoundedTelemetryPipeline::DroppedCount() const noexcept {
    std::scoped_lock lock(mutex_);
    return droppedCount_;
}

void BoundedTelemetryPipeline::Clear() noexcept {
    std::scoped_lock lock(mutex_);
    buffer_.clear();
    droppedCount_ = 0;
}

}  // namespace unifierram::monitoring
