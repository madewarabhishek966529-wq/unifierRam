#include "tests/test_framework.hpp"

#include "core/optimization/benchmark_lab.hpp"
#include "core/optimization/profiles.hpp"
#include "core/optimization/telemetry_store.hpp"
#include "core/safety/safety_controller.hpp"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace unifierram;

hardware::SystemMemorySnapshot MakeRam(std::uint64_t totalGiB, std::uint64_t availMiB) {
    hardware::SystemMemorySnapshot sys{};
    sys.valid = true;
    sys.totalPhysicalBytes = totalGiB * 1024ULL * 1024ULL * 1024ULL;
    sys.availablePhysicalBytes = availMiB * 1024ULL * 1024ULL;
    return sys;
}

class TempDbFile {
public:
    explicit TempDbFile(const std::string& fileName)
        : path_((std::filesystem::temp_directory_path() / fileName).string()) {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    ~TempDbFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
        std::filesystem::remove(path_ + "-wal", ec);
        std::filesystem::remove(path_ + "-shm", ec);
    }

    [[nodiscard]] const std::string& Path() const noexcept { return path_; }

private:
    std::string path_;
};

}  // namespace

TEST(SafetyControllerTest, EnforcesCeilingsLowRamGuardFallbackAndUnderflowSafety) {
    safety::SafetyControllerConfig cfg{};
    cfg.maxSingleAllocationBytes = 1024 * 1024;
    cfg.maxTotalManagedBytes = 2 * 1024 * 1024;
    cfg.minAvailableSystemRamBytes = 512ULL * 1024 * 1024;
    safety::SafetyController controller(cfg);

    const auto healthyRam = MakeRam(16, 4096);
    const auto lowRam = MakeRam(8, 256);

    EXPECT_FALSE(controller.TryReserve(0, healthyRam).safeToProceed);
    EXPECT_FALSE(controller.TryReserve(cfg.maxSingleAllocationBytes + 1, healthyRam).safeToProceed);
    EXPECT_FALSE(controller.TryReserve(1024, lowRam).safeToProceed);

    {
        ASSERT_TRUE(controller.TryReserve(1024 * 1024, healthyRam).safeToProceed);
        safety::ScopedSafetyReservation guard1(controller, 1024 * 1024);
        EXPECT_EQ(controller.ActiveManagedBytes(), 1024ULL * 1024ULL);

        ASSERT_TRUE(controller.TryReserve(1024 * 1024, healthyRam).safeToProceed);
        safety::ScopedSafetyReservation guard2(controller, 1024 * 1024);
        EXPECT_EQ(controller.ActiveManagedBytes(), 2ULL * 1024ULL * 1024ULL);

        // Total ceiling reached -> third reservation blocked.
        EXPECT_FALSE(controller.TryReserve(4096, healthyRam).safeToProceed);
    }

    // Scoped reservations released automatically.
    EXPECT_EQ(controller.ActiveManagedBytes(), 0u);

    // Release larger than active never underflows.
    controller.ReleaseReservation(999999);
    EXPECT_EQ(controller.ActiveManagedBytes(), 0u);

    // Fallback blocks new reservations until cleared.
    controller.TriggerFallback("Timeout test");
    EXPECT_TRUE(controller.IsInFallbackMode());
    EXPECT_FALSE(controller.TryReserve(4096, healthyRam).safeToProceed);

    controller.ClearFallback();
    EXPECT_FALSE(controller.IsInFallbackMode());
    ASSERT_TRUE(controller.TryReserve(4096, healthyRam).safeToProceed);
    controller.ReleaseReservation(4096);
}

TEST(ProfileManagerTest, ExposesFourProfilesAndCaseInsensitiveLookup) {
    optimization::ProfileManager manager;
    EXPECT_EQ(manager.AllProfiles().size(), 4u);
    EXPECT_EQ(
        static_cast<int>(manager.ActiveProfile().kind),
        static_cast<int>(optimization::WorkloadProfileKind::Balanced));

    EXPECT_TRUE(manager.SetActiveProfileByName("gaming"));
    EXPECT_EQ(manager.ActiveProfile().name, "Gaming");
    EXPECT_FALSE(manager.ActiveProfile().allowDiscreteNonLocalFallback);

    EXPECT_TRUE(manager.SetActiveProfileByName("AI"));
    EXPECT_EQ(manager.ActiveProfile().name, "AI");
    EXPECT_GE(manager.ActiveProfile().pressureThresholds.criticalLowSystemRamAvailableRatio, 0.15);

    EXPECT_TRUE(manager.SetActiveProfileByName("Productivity"));
    EXPECT_EQ(manager.ActiveProfile().name, "Productivity");

    EXPECT_FALSE(manager.SetActiveProfileByName("UnknownProfile"));
    EXPECT_EQ(manager.ActiveProfile().name, "Productivity");
}

TEST(BenchmarkLabTest, ComputesStatisticsAndReportsRegressionsHonestly) {
    hardware::AdapterStaticInfo adapter{};
    adapter.description = "Test Adapter";
    adapter.d3d12Architecture.supported = true;
    adapter.d3d12Architecture.uma = true;

    const std::vector<optimization::BenchmarkSample> baseline = {
        {10.0, 1000, 0}, {10.0, 1000, 0}, {10.0, 1000, 0}, {20.0, 1200, 0}};
    const std::vector<optimization::BenchmarkSample> faster = {
        {5.0, 900, 0}, {5.0, 900, 0}, {5.0, 900, 0}, {8.0, 950, 0}};
    const std::vector<optimization::BenchmarkSample> slower = {
        {12.0, 1100, 0}, {12.0, 1100, 0}, {12.0, 1100, 0}, {24.0, 1300, 0}};

    const auto improvedComp = optimization::BenchmarkLab::Compare(
        "TestReuse", "Balanced", adapter, 1024 * 1024, 2, baseline, faster);
    EXPECT_FALSE(improvedComp.regressionDetected);
    EXPECT_LT(improvedComp.avgLatencyDeltaPercent, -10.0);
    EXPECT_EQ(improvedComp.baseline.peakLocalUsageBytes, 1200u);
    EXPECT_EQ(improvedComp.optimized.peakLocalUsageBytes, 950u);
    EXPECT_GT(improvedComp.optimized.estimatedAvgFps, improvedComp.baseline.estimatedAvgFps);

    const auto regressedComp = optimization::BenchmarkLab::Compare(
        "TestRegression", "Balanced", adapter, 1024 * 1024, 2, baseline, slower);
    EXPECT_TRUE(regressedComp.regressionDetected);
    EXPECT_GT(regressedComp.avgLatencyDeltaPercent, 10.0);
}

TEST(SqliteBenchmarkStoreTest, PersistsSettingsAndBoundsBenchmarkRetention) {
    TempDbFile tempDb("unifierram_test_store.db");
    optimization::SqliteBenchmarkStore store(tempDb.Path(), 2);

    std::string err;
    ASSERT_TRUE(store.OpenAndMigrate(err));

    optimization::AppSettings settings{};
    settings.activeProfileName = "Gaming";
    settings.monitoringIntervalMs = 25;  // Clamped to 100ms minimum.
    ASSERT_TRUE(store.SaveSettings(settings, err));

    const auto loaded = store.LoadSettings(err);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->activeProfileName, "Gaming");
    EXPECT_EQ(loaded->monitoringIntervalMs, 100u);

    hardware::AdapterStaticInfo adapter{};
    adapter.description = "SQLite Test GPU";
    adapter.d3d12Architecture.supported = true;
    adapter.d3d12Architecture.uma = true;

    for (int i = 1; i <= 4; ++i) {
        const auto comp = optimization::BenchmarkLab::Compare(
            "Run#" + std::to_string(i),
            "Gaming",
            adapter,
            65536,
            2,
            {{10.0, 100, 0}},
            {{8.0, 80, 0}});
        ASSERT_TRUE(store.SaveBenchmark(comp, err));
    }

    const auto recent = store.ListRecentBenchmarks(10, err);
    ASSERT_EQ(recent.size(), 2u);
    EXPECT_EQ(recent[0].benchmarkName, "Run#4");
    EXPECT_EQ(recent[1].benchmarkName, "Run#3");
}
