#include "tests/test_framework.hpp"

#include "core/hardware/adapter_discovery.hpp"
#include "core/monitoring/budget_watcher.hpp"
#include "core/monitoring/telemetry_collector.hpp"
#include "core/monitoring/telemetry_pipeline.hpp"
#include "core/safety/safety_limits.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace {

using namespace unifierram;
using namespace std::chrono_literals;

class FakeHardwareProbe final : public hardware::IHardwareProbe {
public:
    bool systemQueryOk{true};
    bool adapterQueryOk{true};
    hardware::SystemMemorySnapshot systemSnapshot{};
    std::vector<hardware::AdapterMemorySample> adapterSamples{};
    mutable std::atomic<int> captureCalls{0};

    bool QuerySystemMemory(hardware::SystemMemorySnapshot& outSystem) const override {
        if (!systemQueryOk) {
            outSystem = hardware::SystemMemorySnapshot{};
            outSystem.valid = false;
            outSystem.win32Error = 5;
            return false;
        }
        outSystem = systemSnapshot;
        return true;
    }

    bool EnumerateAdapters(
        bool /*queryD3d12Architecture*/,
        std::vector<hardware::AdapterStaticInfo>& outAdapters,
        std::vector<std::string>& outWarnings) const override {
        outAdapters.clear();
        if (!adapterQueryOk) {
            outWarnings.push_back("Fake adapter enumeration failure");
            return false;
        }
        for (const auto& sample : adapterSamples) {
            hardware::AdapterStaticInfo info{};
            info.adapterIndex = sample.adapterIndex;
            info.luid = sample.luid;
            info.description = sample.description;
            info.kind = sample.kind;
            info.dedicatedVideoMemoryBytes = sample.dedicatedVideoMemoryBytes;
            info.dedicatedSystemMemoryBytes = sample.dedicatedSystemMemoryBytes;
            info.sharedSystemMemoryBytes = sample.sharedSystemMemoryBytes;
            info.d3d12Architecture = sample.d3d12Architecture;
            outAdapters.push_back(info);
        }
        return true;
    }

    bool CaptureMemorySamples(
        bool /*queryD3d12Architecture*/,
        std::vector<hardware::AdapterMemorySample>& outSamples,
        std::vector<std::string>& outWarnings) const override {
        captureCalls.fetch_add(1, std::memory_order_relaxed);
        if (!adapterQueryOk) {
            outSamples.clear();
            outWarnings.push_back("Fake adapter sample capture failure");
            return false;
        }
        outSamples = adapterSamples;
        return true;
    }
};

}  // namespace

TEST(HardwareArchitectureTest, ClassifiesStrictlyFromD3d12SupportAndFlags) {
    hardware::D3d12ArchitectureInfo unsupported{};
    unsupported.supported = false;
    unsupported.uma = true;
    unsupported.cacheCoherentUma = true;
    EXPECT_EQ(
        static_cast<int>(unsupported.Classify()),
        static_cast<int>(hardware::ArchitectureTopology::Unknown));

    hardware::D3d12ArchitectureInfo coherentUma{};
    coherentUma.supported = true;
    coherentUma.uma = true;
    coherentUma.cacheCoherentUma = true;
    EXPECT_EQ(
        static_cast<int>(coherentUma.Classify()),
        static_cast<int>(hardware::ArchitectureTopology::IntegratedUmaCacheCoherent));

    hardware::D3d12ArchitectureInfo nonCoherentUma{};
    nonCoherentUma.supported = true;
    nonCoherentUma.uma = true;
    nonCoherentUma.cacheCoherentUma = false;
    EXPECT_EQ(
        static_cast<int>(nonCoherentUma.Classify()),
        static_cast<int>(hardware::ArchitectureTopology::IntegratedUmaNonCoherent));

    hardware::D3d12ArchitectureInfo discrete{};
    discrete.supported = true;
    discrete.uma = false;
    discrete.cacheCoherentUma = false;
    EXPECT_EQ(
        static_cast<int>(discrete.Classify()),
        static_cast<int>(hardware::ArchitectureTopology::DiscreteOrNonUma));
}

TEST(TelemetryModelTest, MissingOrZeroBudgetReturnsNulloptInsteadOfZero) {
    hardware::SegmentBudgetInfo unsupported{};
    unsupported.supported = false;
    unsupported.budgetBytes = 1024;
    unsupported.currentUsageBytes = 512;
    EXPECT_FALSE(unsupported.UsageRatio().has_value());

    hardware::SegmentBudgetInfo zeroBudget{};
    zeroBudget.supported = true;
    zeroBudget.budgetBytes = 0;
    zeroBudget.currentUsageBytes = 0;
    EXPECT_FALSE(zeroBudget.UsageRatio().has_value());

    hardware::SegmentBudgetInfo valid{};
    valid.supported = true;
    valid.budgetBytes = 1000;
    valid.currentUsageBytes = 850;
    ASSERT_TRUE(valid.UsageRatio().has_value());
    EXPECT_NEAR(*valid.UsageRatio(), 0.85, 1e-9);
}

TEST(SafetyLimitsTest, ClampsSamplingIntervalAndCapacitySafely) {
    EXPECT_EQ(
        safety::ClampSamplingInterval(0ms).count(),
        safety::kMinSamplingInterval.count());
    EXPECT_EQ(
        safety::ClampSamplingInterval(10ms).count(),
        safety::kMinSamplingInterval.count());
    EXPECT_EQ(
        safety::ClampSamplingInterval(1000ms).count(),
        1000);
    EXPECT_EQ(
        safety::ClampSamplingInterval(300000ms).count(),
        safety::kMaxSamplingInterval.count());

    EXPECT_EQ(safety::ClampTelemetryCapacity(0), 1u);
    EXPECT_EQ(
        safety::ClampTelemetryCapacity(99999999u),
        safety::kMaxTelemetryCapacity);
    EXPECT_TRUE(safety::IsAllocationSizeWithinCeiling(1024));
    EXPECT_FALSE(safety::IsAllocationSizeWithinCeiling(0));
    EXPECT_FALSE(safety::IsAllocationSizeWithinCeiling(
        safety::kMaxSingleExperimentAllocationBytes + 1));
    EXPECT_TRUE(safety::IsValidAdapterIndex(0, 2));
    EXPECT_FALSE(safety::IsValidAdapterIndex(2, 2));
}

TEST(BoundedTelemetryPipelineTest, RetainsBoundedWindowAndTracksDrops) {
    monitoring::BoundedTelemetryPipeline pipeline(3);
    EXPECT_EQ(pipeline.Capacity(), 3u);
    EXPECT_EQ(pipeline.Size(), 0u);
    EXPECT_FALSE(pipeline.Latest().has_value());

    for (std::uint64_t seq = 1; seq <= 5; ++seq) {
        monitoring::TelemetrySnapshot snap{};
        snap.sequenceId = seq;
        pipeline.Push(snap);
    }

    EXPECT_EQ(pipeline.Size(), 3u);
    EXPECT_EQ(pipeline.DroppedCount(), 2u);
    ASSERT_TRUE(pipeline.Latest().has_value());
    EXPECT_EQ(pipeline.Latest()->sequenceId, 5u);

    const auto recent = pipeline.Recent(10);
    ASSERT_EQ(recent.size(), 3u);
    EXPECT_EQ(recent[0].sequenceId, 3u);
    EXPECT_EQ(recent[1].sequenceId, 4u);
    EXPECT_EQ(recent[2].sequenceId, 5u);

    pipeline.Clear();
    EXPECT_EQ(pipeline.Size(), 0u);
    EXPECT_EQ(pipeline.DroppedCount(), 0u);
}

TEST(TelemetryCollectorTest, CollectsSynchronouslyAndHandlesProbeErrors) {
    FakeHardwareProbe probe{};
    probe.systemQueryOk = false;
    probe.adapterQueryOk = false;

    monitoring::BoundedTelemetryPipeline pipeline(8);
    monitoring::TelemetryCollector collector(
        probe,
        pipeline,
        monitoring::CollectorConfig{100ms, false});

    const auto snapshot = collector.CollectOnce();
    EXPECT_EQ(snapshot.sequenceId, 1u);
    EXPECT_FALSE(snapshot.systemMemory.valid);
    EXPECT_TRUE(snapshot.adapters.empty());
    EXPECT_GE(snapshot.warnings.size(), 2u);
    EXPECT_EQ(pipeline.Size(), 1u);
}

TEST(TelemetryCollectorTest, RunsPeriodicBackgroundCollectionAndStopsCleanly) {
    FakeHardwareProbe probe{};
    probe.systemSnapshot.valid = true;
    probe.systemSnapshot.totalPhysicalBytes = 16ULL * 1024 * 1024 * 1024;
    probe.systemSnapshot.availablePhysicalBytes = 8ULL * 1024 * 1024 * 1024;

    monitoring::BoundedTelemetryPipeline pipeline(16);
    monitoring::TelemetryCollector collector(
        probe,
        pipeline,
        monitoring::CollectorConfig{100ms, false});

    EXPECT_EQ(collector.Interval().count(), 100);
    collector.Start();
    EXPECT_TRUE(collector.IsRunning());

    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (pipeline.Size() < 2 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(20ms);
    }

    collector.Stop();
    EXPECT_FALSE(collector.IsRunning());
    EXPECT_GE(pipeline.Size(), 2u);
    EXPECT_GE(probe.captureCalls.load(), 2);
}

TEST(LiveWindowsHardwareProbeTest, EnumeratesSystemMemoryAndDxgiD3d12AdaptersSafely) {
    hardware::DxgiD3d12HardwareProbe probe{};

    hardware::SystemMemorySnapshot sys{};
    ASSERT_TRUE(probe.QuerySystemMemory(sys));
    EXPECT_TRUE(sys.valid);
    EXPECT_GT(sys.totalPhysicalBytes, 0u);

    std::vector<hardware::AdapterStaticInfo> adapters;
    std::vector<std::string> warnings;
    ASSERT_TRUE(probe.EnumerateAdapters(true, adapters, warnings));
    EXPECT_GE(adapters.size(), 1u);

    std::vector<hardware::AdapterMemorySample> samples;
    ASSERT_TRUE(probe.CaptureMemorySamples(true, samples, warnings));
    EXPECT_EQ(samples.size(), adapters.size());

    for (const auto& sample : samples) {
        EXPECT_FALSE(sample.description.empty());
        if (sample.d3d12Architecture.supported) {
            EXPECT_NE(
                static_cast<int>(sample.d3d12Architecture.Classify()),
                static_cast<int>(hardware::ArchitectureTopology::Unknown));
        }
    }
}

TEST(DxgiBudgetWatcherTest, RegistersAdaptersAndSupportsImmediateCollectorWakeup) {
    FakeHardwareProbe probe{};
    probe.systemSnapshot.valid = true;
    probe.systemSnapshot.totalPhysicalBytes = 16ULL * 1024 * 1024 * 1024;
    probe.systemSnapshot.availablePhysicalBytes = 8ULL * 1024 * 1024 * 1024;

    monitoring::BoundedTelemetryPipeline pipeline(8);
    monitoring::TelemetryCollector collector(
        probe, pipeline, monitoring::CollectorConfig{10000ms, false});

    monitoring::DxgiBudgetWatcher watcher([&collector]() {
        collector.RequestImmediateSample();
    });

    std::string err;
    ASSERT_TRUE(watcher.Start(err));
    EXPECT_TRUE(watcher.IsRunning());
    EXPECT_GE(watcher.RegisteredAdapterCount(), 1u);

    collector.Start();
    const auto initialDeadline = std::chrono::steady_clock::now() + 2s;
    while (pipeline.Size() < 1 && std::chrono::steady_clock::now() < initialDeadline) {
        std::this_thread::sleep_for(10ms);
    }
    ASSERT_GE(pipeline.Size(), 1u);

    // Collector interval is 10s; RequestImmediateSample must wake it immediately.
    collector.RequestImmediateSample();
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (pipeline.Size() < 2 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }

    collector.Stop();
    watcher.Stop();
    EXPECT_FALSE(watcher.IsRunning());
    EXPECT_GE(pipeline.Size(), 2u);
}
