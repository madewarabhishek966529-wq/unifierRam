#pragma once

#include "core/hardware/adapter_discovery.hpp"
#include "core/monitoring/telemetry_pipeline.hpp"
#include "core/safety/safety_limits.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace unifierram::monitoring {

struct CollectorConfig {
    std::chrono::milliseconds interval{safety::kDefaultSamplingInterval};
    bool queryD3d12Architecture{true};
};

/// Periodically queries an IHardwareProbe on a background jthread without busy-waiting.
class TelemetryCollector {
public:
    using SnapshotCallback = std::function<void(const TelemetrySnapshot&)>;

    TelemetryCollector(
        const hardware::IHardwareProbe& probe,
        BoundedTelemetryPipeline& pipeline,
        CollectorConfig config = {},
        SnapshotCallback onSnapshot = {});

    ~TelemetryCollector();

    TelemetryCollector(const TelemetryCollector&) = delete;
    TelemetryCollector& operator=(const TelemetryCollector&) = delete;

    void Start();
    void Stop();
    void RequestImmediateSample() noexcept;

    [[nodiscard]] bool IsRunning() const noexcept;
    [[nodiscard]] std::chrono::milliseconds Interval() const noexcept;

    /// Captures one sample synchronously and pushes it to the pipeline.
    [[nodiscard]] TelemetrySnapshot CollectOnce();

private:
    void RunLoop(std::stop_token stopToken);

    const hardware::IHardwareProbe& probe_;
    BoundedTelemetryPipeline& pipeline_;
    CollectorConfig config_;
    SnapshotCallback onSnapshot_;

    std::atomic<std::uint64_t> nextSequenceId_{1};
    mutable std::mutex lifecycleMutex_;
    std::condition_variable_any stopCv_;
    std::jthread worker_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> wakeGeneration_{0};
};

}  // namespace unifierram::monitoring
