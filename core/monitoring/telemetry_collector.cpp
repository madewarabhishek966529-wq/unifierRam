#include "core/monitoring/telemetry_collector.hpp"

namespace unifierram::monitoring {

TelemetryCollector::TelemetryCollector(
    const hardware::IHardwareProbe& probe,
    BoundedTelemetryPipeline& pipeline,
    CollectorConfig config,
    SnapshotCallback onSnapshot)
    : probe_(probe),
      pipeline_(pipeline),
      config_(CollectorConfig{
          safety::ClampSamplingInterval(config.interval),
          config.queryD3d12Architecture}),
      onSnapshot_(std::move(onSnapshot)) {}

TelemetryCollector::~TelemetryCollector() {
    Stop();
}

void TelemetryCollector::Start() {
    std::scoped_lock lock(lifecycleMutex_);
    if (worker_.joinable()) {
        return;
    }

    running_.store(true, std::memory_order_release);
    worker_ = std::jthread([this](std::stop_token token) { RunLoop(token); });
}

void TelemetryCollector::Stop() {
    std::jthread localWorker;
    {
        std::scoped_lock lock(lifecycleMutex_);
        if (!worker_.joinable()) {
            running_.store(false, std::memory_order_release);
            return;
        }
        worker_.request_stop();
        stopCv_.notify_all();
        localWorker = std::move(worker_);
    }
    if (localWorker.joinable()) {
        localWorker.join();
    }
    running_.store(false, std::memory_order_release);
}

void TelemetryCollector::RequestImmediateSample() noexcept {
    wakeGeneration_.fetch_add(1, std::memory_order_acq_rel);
    stopCv_.notify_all();
}

bool TelemetryCollector::IsRunning() const noexcept {
    return running_.load(std::memory_order_acquire);
}

std::chrono::milliseconds TelemetryCollector::Interval() const noexcept {
    return config_.interval;
}

TelemetrySnapshot TelemetryCollector::CollectOnce() {
    TelemetrySnapshot snapshot{};
    snapshot.sequenceId = nextSequenceId_.fetch_add(1, std::memory_order_relaxed);
    snapshot.capturedAtSteady = std::chrono::steady_clock::now();
    snapshot.capturedAtUtc = std::chrono::system_clock::now();

    if (!probe_.QuerySystemMemory(snapshot.systemMemory)) {
        snapshot.warnings.push_back(
            "System memory query failed (Win32 error " +
            std::to_string(snapshot.systemMemory.win32Error) + ")");
    }

    if (!probe_.CaptureMemorySamples(
            config_.queryD3d12Architecture, snapshot.adapters, snapshot.warnings)) {
        snapshot.warnings.push_back("Adapter memory enumeration failed");
    }

    pipeline_.Push(snapshot);
    if (onSnapshot_) {
        onSnapshot_(snapshot);
    }
    return snapshot;
}

void TelemetryCollector::RunLoop(std::stop_token stopToken) {
    while (!stopToken.stop_requested()) {
        const std::uint64_t seenGeneration = wakeGeneration_.load(std::memory_order_acquire);
        (void)CollectOnce();

        std::unique_lock lock(lifecycleMutex_);
        stopCv_.wait_for(
            lock,
            stopToken,
            config_.interval,
            [this, seenGeneration, &stopToken] {
                return stopToken.stop_requested() ||
                       wakeGeneration_.load(std::memory_order_acquire) != seenGeneration;
            });
    }
    running_.store(false, std::memory_order_release);
}

}  // namespace unifierram::monitoring
