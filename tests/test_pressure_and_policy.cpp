#include "tests/test_framework.hpp"

#include "core/memory/policy_engine.hpp"
#include "core/memory/pressure_detector.hpp"

#include <chrono>

namespace {

using namespace unifierram;
using namespace std::chrono_literals;

hardware::SystemMemorySnapshot MakeSystemRam(
    std::uint64_t totalGiB,
    std::uint64_t availableMiB) {
    hardware::SystemMemorySnapshot sys{};
    sys.valid = true;
    sys.totalPhysicalBytes = totalGiB * 1024ULL * 1024ULL * 1024ULL;
    sys.availablePhysicalBytes = availableMiB * 1024ULL * 1024ULL;
    sys.memoryLoadPercent = static_cast<std::uint32_t>(
        100ULL - (sys.availablePhysicalBytes * 100ULL / sys.totalPhysicalBytes));
    return sys;
}

hardware::AdapterMemorySample MakeAdapterSample(
    std::uint32_t index,
    hardware::AdapterLuid luid,
    bool uma,
    std::uint64_t localBudgetBytes,
    std::uint64_t localUsageBytes,
    bool localSupported = true,
    std::uint64_t nonLocalBudgetBytes = 4ULL * 1024 * 1024 * 1024,
    std::uint64_t nonLocalUsageBytes = 256ULL * 1024 * 1024) {
    hardware::AdapterMemorySample sample{};
    sample.adapterIndex = index;
    sample.luid = luid;
    sample.description = uma ? "Integrated Test GPU" : "Discrete Test GPU";
    sample.kind = hardware::AdapterKind::Hardware;
    sample.d3d12Architecture.supported = true;
    sample.d3d12Architecture.uma = uma;
    sample.d3d12Architecture.cacheCoherentUma = uma;

    sample.localSegment.supported = localSupported;
    sample.localSegment.budgetBytes = localBudgetBytes;
    sample.localSegment.currentUsageBytes = localUsageBytes;

    sample.nonLocalSegment.supported = !uma && nonLocalBudgetBytes > 0;
    sample.nonLocalSegment.budgetBytes = nonLocalBudgetBytes;
    sample.nonLocalSegment.currentUsageBytes = nonLocalUsageBytes;
    return sample;
}

}  // namespace

TEST(PressureDetectorTest, IgnoresTransientSpikesBeforeDwellCompletes) {
    memory::PressureDetector detector{};
    const auto t0 = std::chrono::steady_clock::time_point{100s};
    const auto sys = MakeSystemRam(16, 8192);
    const hardware::AdapterLuid luid{0x1001, 0};

    auto eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 850), sys, t0, t0);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Normal));

    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 850), sys, t0 + 4s, t0 + 4s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Normal));

    // Drops below threshold at +5s: dwell resets, never escalates.
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 600), sys, t0 + 5s, t0 + 5s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Normal));
}

TEST(PressureDetectorTest, EscalatesWarningAndCriticalAndAppliesHysteresisToClear) {
    memory::PressureDetector detector{};
    const auto t0 = std::chrono::steady_clock::time_point{200s};
    const auto sys = MakeSystemRam(16, 8192);
    const hardware::AdapterLuid luid{0x2001, 0};

    // Warning threshold >= 80% for 5 seconds.
    (void)detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 820), sys, t0, t0);
    auto eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 820), sys, t0 + 5s, t0 + 5s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Warning));

    // Inside hysteresis zone [72%, 80%) for 15 seconds: remains Warning.
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 750), sys, t0 + 10s, t0 + 10s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Warning));
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 750), sys, t0 + 25s, t0 + 25s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Warning));

    // Critical threshold >= 90% for 3 seconds.
    (void)detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 930), sys, t0 + 26s, t0 + 26s);
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 930), sys, t0 + 28s, t0 + 28s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Warning));
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 930), sys, t0 + 29s, t0 + 29s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Critical));

    // Clear critical (< 82% for 10s) while >= 72% steps down Critical -> Warning.
    (void)detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 780), sys, t0 + 30s, t0 + 30s);
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 780), sys, t0 + 39s, t0 + 39s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Critical));
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 780), sys, t0 + 40s, t0 + 40s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Warning));

    // Clear warning (< 72% for 10s) returns to Normal.
    (void)detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 680), sys, t0 + 41s, t0 + 41s);
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 680), sys, t0 + 51s, t0 + 51s);
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Normal));
}

TEST(PressureDetectorTest, RejectsUnsupportedStaleAndNonMonotonicTelemetry) {
    memory::PressureDetector detector{};
    const auto t0 = std::chrono::steady_clock::time_point{300s};
    const auto sys = MakeSystemRam(16, 8192);
    const hardware::AdapterLuid luid{0x3001, 0};

    // Unsupported query must be InvalidOrUnsupported and Unknown.
    auto eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 0, 0, false), sys, t0, t0);
    EXPECT_EQ(
        static_cast<int>(eval.validity),
        static_cast<int>(memory::TelemetryValidity::InvalidOrUnsupported));
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Unknown));

    // Stale sample (> 5s old).
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 950), sys, t0, t0 + 10s);
    EXPECT_EQ(
        static_cast<int>(eval.validity),
        static_cast<int>(memory::TelemetryValidity::Stale));
    EXPECT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Unknown));

    // Valid sample followed by out-of-order timestamp.
    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 500), sys, t0 + 12s, t0 + 12s);
    EXPECT_EQ(static_cast<int>(eval.validity), static_cast<int>(memory::TelemetryValidity::Valid));

    eval = detector.EvaluateAdapter(
        MakeAdapterSample(0, luid, true, 1000, 950), sys, t0 + 11s, t0 + 12s);
    EXPECT_EQ(
        static_cast<int>(eval.validity),
        static_cast<int>(memory::TelemetryValidity::NonMonotonicTimestamp));
}

TEST(PressureDetectorTest, TracksAdaptersIndependentlyByLuid) {
    memory::PressureDetector detector{};
    const auto t0 = std::chrono::steady_clock::time_point{400s};
    const auto sys = MakeSystemRam(16, 8192);
    const hardware::AdapterLuid igpuLuid{0x4001, 0};
    const hardware::AdapterLuid dgpuLuid{0x4002, 0};

    const auto igpuHot = MakeAdapterSample(0, igpuLuid, true, 1000, 950);
    const auto dgpuCool = MakeAdapterSample(1, dgpuLuid, false, 1000, 200);

    (void)detector.EvaluateAdapter(igpuHot, sys, t0, t0);
    (void)detector.EvaluateAdapter(dgpuCool, sys, t0, t0);

    const auto igpuEval = detector.EvaluateAdapter(igpuHot, sys, t0 + 3s, t0 + 3s);
    const auto dgpuEval = detector.EvaluateAdapter(dgpuCool, sys, t0 + 3s, t0 + 3s);

    EXPECT_EQ(static_cast<int>(igpuEval.level), static_cast<int>(memory::PressureLevel::Critical));
    EXPECT_EQ(static_cast<int>(dgpuEval.level), static_cast<int>(memory::PressureLevel::Normal));
}

TEST(PolicyEngineTest, DisallowsSharedMemoryGrowthWhenSystemRamCriticallyLow) {
    memory::PressureDetector detector{};
    memory::PolicyEngine policy{};
    const auto t0 = std::chrono::steady_clock::time_point{500s};

    // 8 GiB total, 512 MiB available -> critically low system RAM.
    const auto lowSysRam = MakeSystemRam(8, 512);
    const hardware::AdapterLuid dgpuLuid{0x5001, 0};
    const auto dgpuWarning = MakeAdapterSample(1, dgpuLuid, false, 1000, 850);

    (void)detector.EvaluateAdapter(dgpuWarning, lowSysRam, t0, t0);
    const auto eval = detector.EvaluateAdapter(dgpuWarning, lowSysRam, t0 + 5s, t0 + 5s);
    ASSERT_TRUE(eval.systemRamCriticallyLow);
    ASSERT_EQ(static_cast<int>(eval.level), static_cast<int>(memory::PressureLevel::Warning));

    const auto rec = policy.Recommend(dgpuWarning, lowSysRam, eval);
    EXPECT_TRUE(rec.advisoryOnly);
    EXPECT_FALSE(rec.allowSharedMemoryIncrease);
    EXPECT_EQ(
        static_cast<int>(rec.primaryAction),
        static_cast<int>(memory::RecommendationAction::ReuseOwnedResources));
    EXPECT_FALSE(rec.reason.empty());
}

TEST(PolicyEngineTest, UsesSafeNoOpOnInvalidTelemetryAndPrioritizesReuseOnWarning) {
    memory::PolicyEngine policy{};
    const auto healthyRam = MakeSystemRam(16, 8192);
    const hardware::AdapterLuid luid{0x6001, 0};
    const auto sample = MakeAdapterSample(0, luid, true, 1000, 850);

    memory::AdapterPressureEvaluation invalidEval{};
    invalidEval.adapterIndex = 0;
    invalidEval.luid = luid;
    invalidEval.validity = memory::TelemetryValidity::InvalidOrUnsupported;
    invalidEval.level = memory::PressureLevel::Unknown;
    invalidEval.reason = "Unsupported";

    const auto noopRec = policy.Recommend(sample, healthyRam, invalidEval);
    EXPECT_EQ(
        static_cast<int>(noopRec.primaryAction),
        static_cast<int>(memory::RecommendationAction::None));
    EXPECT_FALSE(noopRec.allowSharedMemoryIncrease);

    memory::AdapterPressureEvaluation criticalEval{};
    criticalEval.adapterIndex = 0;
    criticalEval.luid = luid;
    criticalEval.validity = memory::TelemetryValidity::Valid;
    criticalEval.level = memory::PressureLevel::Critical;
    criticalEval.reason = "Critical usage";

    const auto critRec = policy.Recommend(sample, healthyRam, criticalEval);
    EXPECT_EQ(
        static_cast<int>(critRec.primaryAction),
        static_cast<int>(memory::RecommendationAction::ReleaseUnusedResources));
    EXPECT_FALSE(critRec.allowSharedMemoryIncrease);
}

TEST(PolicyEngineTest, DisallowsSharedMemoryGrowthWhenCommitHeadroomCriticallyLow) {
    memory::PressureDetector detector{};
    memory::PolicyEngine policy{};
    const auto t0 = std::chrono::steady_clock::time_point{600s};

    // Physical RAM healthy, but commit available < 10% (1 GiB / 20 GiB).
    auto constrainedCommit = MakeSystemRam(16, 8192);
    constrainedCommit.totalPageFileBytes = 20ULL * 1024 * 1024 * 1024;
    constrainedCommit.availablePageFileBytes = 1024ULL * 1024 * 1024;

    const hardware::AdapterLuid dgpuLuid{0x7001, 0};
    const auto dgpuWarning = MakeAdapterSample(1, dgpuLuid, false, 1000, 850);

    (void)detector.EvaluateAdapter(dgpuWarning, constrainedCommit, t0, t0);
    const auto eval = detector.EvaluateAdapter(dgpuWarning, constrainedCommit, t0 + 5s, t0 + 5s);
    EXPECT_FALSE(eval.systemRamCriticallyLow);
    EXPECT_TRUE(eval.systemCommitCriticallyLow);

    const auto rec = policy.Recommend(dgpuWarning, constrainedCommit, eval);
    EXPECT_FALSE(rec.allowSharedMemoryIncrease);
    EXPECT_EQ(
        static_cast<int>(rec.primaryAction),
        static_cast<int>(memory::RecommendationAction::ReuseOwnedResources));
}

#if !defined(UNIFIERRAM_HAS_GTEST)
UNIFIERRAM_DEFINE_TEST_MAIN()
#endif
