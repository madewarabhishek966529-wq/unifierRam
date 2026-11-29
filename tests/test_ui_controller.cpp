#include "tests/test_framework.hpp"

#include "apps/ui/ui_state.hpp"

#include <atomic>

namespace {

using namespace unifierram;

}  // namespace

TEST(UiControllerTest, InitializesLiveTelemetrySwitchesTabsAndProfilesCleanly) {
    std::atomic<int> wakeCount{0};
    ui::UiController controller([&wakeCount]() {
        wakeCount.fetch_add(1, std::memory_order_relaxed);
    });

    controller.Initialize();
    auto snap = controller.Snapshot();
    EXPECT_GE(snap.sequenceId, 1u);
    EXPECT_TRUE(snap.systemMemory.valid);
    EXPECT_GE(snap.adapters.size(), 1u);
    EXPECT_GE(snap.pipelineSize, 1u);

    controller.SetActiveTab(ui::UiTab::BenchmarkLab);
    EXPECT_EQ(
        static_cast<int>(controller.Snapshot().activeTab),
        static_cast<int>(ui::UiTab::BenchmarkLab));

    controller.SetActiveProfile("Gaming");
    snap = controller.Snapshot();
    EXPECT_EQ(snap.activeProfileName, "Gaming");

    controller.SetActiveProfile("Balanced");
    EXPECT_EQ(controller.Snapshot().activeProfileName, "Balanced");

    controller.SetExperimentIterations(10);
    controller.SetExperimentBufferKb(256);
    snap = controller.Snapshot();
    EXPECT_EQ(snap.expIterations, 10u);
    EXPECT_EQ(snap.expBufferSizeKb, 256u);

    controller.Shutdown();
    EXPECT_GE(wakeCount.load(), 1);
}
