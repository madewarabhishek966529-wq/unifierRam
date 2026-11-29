#include "tests/test_framework.hpp"

#include "core/graphics/d3d12_experiment.hpp"
#include "core/hardware/adapter_discovery.hpp"
#include "core/safety/safety_controller.hpp"
#include "sdk/include/unifierram_sdk.h"
#include "sdk/include/unifierram_sdk.hpp"

namespace {

using namespace unifierram;

}  // namespace

TEST(D3d12ExperimentRunnerTest, FallsBackSafelyOnOutOfRangeAdapterOrCeilingViolation) {
    hardware::DxgiD3d12HardwareProbe probe;
    safety::SafetyControllerConfig cfg{};
    cfg.minAvailableSystemRamBytes = 64ULL * 1024 * 1024;
    safety::SafetyController controller(cfg);
    graphics::D3d12ExperimentRunner runner;

    graphics::ExperimentConfig badAdapter{};
    badAdapter.targetAdapterIndex = 999;
    badAdapter.iterations = 2;
    badAdapter.bufferSizeBytes = 65536;
    badAdapter.workingSetBuffers = 1;

    const auto badAdapterRes = runner.Run(badAdapter, probe, controller);
    EXPECT_FALSE(badAdapterRes.success);
    EXPECT_TRUE(badAdapterRes.fellBackToNoOp);
    EXPECT_EQ(controller.ActiveManagedBytes(), 0u);

    safety::SafetyControllerConfig tinyCfg{};
    tinyCfg.maxSingleAllocationBytes = 65536;
    tinyCfg.maxTotalManagedBytes = 65536;
    tinyCfg.minAvailableSystemRamBytes = 64ULL * 1024 * 1024;
    safety::SafetyController tinyController(tinyCfg);

    graphics::ExperimentConfig tooLarge{};
    tooLarge.targetAdapterIndex = 0;
    tooLarge.iterations = 2;
    tooLarge.bufferSizeBytes = 256ULL * 1024;
    tooLarge.workingSetBuffers = 2;

    const auto blockedRes = runner.Run(tooLarge, probe, tinyController);
    EXPECT_FALSE(blockedRes.success);
    EXPECT_TRUE(blockedRes.fellBackToNoOp);
    EXPECT_EQ(tinyController.ActiveManagedBytes(), 0u);
}

TEST(D3d12ExperimentRunnerTest, ExecutesSmallBoundedD3d12BaselineAndPlacedReuseOnAdapter0) {
    hardware::DxgiD3d12HardwareProbe probe;
    hardware::SystemMemorySnapshot sys{};
    ASSERT_TRUE(probe.QuerySystemMemory(sys));
    ASSERT_TRUE(sys.valid);

    safety::SafetyControllerConfig cfg{};
    cfg.maxSingleAllocationBytes = 32ULL * 1024 * 1024;
    cfg.maxTotalManagedBytes = 64ULL * 1024 * 1024;
    cfg.minAvailableSystemRamBytes = 64ULL * 1024 * 1024;
    safety::SafetyController controller(cfg);

    graphics::D3d12ExperimentRunner runner;
    graphics::ExperimentConfig expCfg{};
    expCfg.targetAdapterIndex = 0;
    expCfg.iterations = 4;
    expCfg.bufferSizeBytes = 128ULL * 1024;
    expCfg.workingSetBuffers = 2;
    expCfg.profileName = "Balanced";

    const auto result = runner.Run(expCfg, probe, controller);
    ASSERT_TRUE(result.success);
    EXPECT_FALSE(result.fellBackToNoOp);
    EXPECT_EQ(result.comparison.baseline.sampleCount, 4u);
    EXPECT_EQ(result.comparison.optimized.sampleCount, 4u);
    EXPECT_GT(result.comparison.baseline.avgMs, 0.0);
    EXPECT_GT(result.comparison.optimized.avgMs, 0.0);
    EXPECT_FALSE(result.comparison.verdict.empty());
    EXPECT_EQ(controller.ActiveManagedBytes(), 0u);
}

TEST(SdkIntegrationTest, ValidatesAbiVersionEnumeratesAdaptersAndEvaluatesAdvisory) {
    UnifierRamContext* badVerCtx = nullptr;
    EXPECT_EQ(
        unifierram_create(999u, "Balanced", &badVerCtx),
        UNIFIERRAM_STATUS_UNSUPPORTED_VERSION);
    EXPECT_EQ(badVerCtx, nullptr);

    UnifierRamContext* badProfCtx = nullptr;
    EXPECT_EQ(
        unifierram_create(UNIFIERRAM_SDK_API_VERSION, "NonExistent", &badProfCtx),
        UNIFIERRAM_STATUS_INVALID_ARG);
    EXPECT_EQ(badProfCtx, nullptr);

    sdk::Client client("Balanced");
    ASSERT_TRUE(client.IsValid());

    const auto adapters = client.EnumerateAdapters();
    ASSERT_GE(adapters.size(), 1u);

    const auto advisory = client.EvaluateAdvisory(0);
    ASSERT_TRUE(advisory.has_value());
    EXPECT_GT(advisory->system_total_physical_bytes, 0u);

    // Over-ceiling request (> 256 MiB) must be blocked cleanly.
    EXPECT_EQ(
        client.BeginOwnedAllocation(512ULL * 1024 * 1024),
        UNIFIERRAM_STATUS_SAFETY_BLOCKED);
    EXPECT_EQ(client.ActiveManagedBytes(), 0u);

    if (advisory->system_available_physical_bytes >= 512ULL * 1024 * 1024) {
        ASSERT_EQ(client.BeginOwnedAllocation(1024ULL * 1024), UNIFIERRAM_STATUS_OK);
        EXPECT_EQ(client.ActiveManagedBytes(), 1024ULL * 1024);
        ASSERT_EQ(client.EndOwnedAllocation(1024ULL * 1024), UNIFIERRAM_STATUS_OK);
        EXPECT_EQ(client.ActiveManagedBytes(), 0u);
    }
}
