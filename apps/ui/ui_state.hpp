#pragma once

#include "apps/service/named_pipe_ipc.hpp"
#include "core/graphics/d3d12_experiment.hpp"
#include "core/hardware/adapter_discovery.hpp"
#include "core/memory/policy_engine.hpp"
#include "core/memory/pressure_detector.hpp"
#include "core/monitoring/budget_watcher.hpp"
#include "core/monitoring/telemetry_collector.hpp"
#include "core/monitoring/telemetry_pipeline.hpp"
#include "core/optimization/benchmark_lab.hpp"
#include "core/optimization/profiles.hpp"
#include "core/optimization/telemetry_store.hpp"
#include "core/safety/safety_controller.hpp"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace unifierram::ui {

inline constexpr std::size_t kUiHistorySamples = 60;

enum class UiSection {
    UnifiedMemory = 0,
    SystemRam = 1,
    AdapterDetail = 2,
    BenchmarkLab = 3,
    PolicyAndSafety = 4
};

struct UnifiedMemorySummary {
    std::uint64_t systemTotalPhysicalBytes{0};
    std::uint64_t systemInUseBytes{0};
    std::uint64_t systemAvailableBytes{0};
    std::uint64_t systemCommittedBytes{0};
    std::uint64_t systemCommitLimitBytes{0};

    std::uint64_t distinctDedicatedVramBytes{0};
    std::uint64_t sharedGpuSystemPoolBytes{0};
    std::uint64_t combinedPhysicalHardwareBytes{0};

    std::uint64_t totalProcessLocalBudgetBytes{0};
    std::uint64_t totalProcessLocalUsageBytes{0};
    std::uint64_t totalProcessNonLocalBudgetBytes{0};
    std::uint64_t totalProcessNonLocalUsageBytes{0};

    double systemRamUsagePercent{0.0};
    double commitUsagePercent{0.0};
    double processGpuLocalUsagePercent{0.0};
    double combinedActivePercent{0.0};
    memory::PressureLevel worstPressure{memory::PressureLevel::Normal};
};

struct AdapterViewModel {
    hardware::AdapterStaticInfo staticInfo{};
    hardware::AdapterMemorySample sample{};
    memory::AdapterPressureEvaluation pressure{};
    memory::PolicyRecommendation recommendation{};
    std::vector<double> localHistoryPct;
    std::vector<double> nonLocalHistoryPct;
};

struct UiRenderSnapshot {
    UiSection activeSection{UiSection::UnifiedMemory};
    std::string activeProfileName{"Balanced"};
    std::string activeProfileDescription;
    memory::PressureThresholds activeThresholds{};
    safety::SafetyControllerConfig activeSafetyConfig{};
    bool safetyInFallback{false};
    std::string safetyFallbackReason;
    std::uint64_t activeManagedBytes{0};

    std::uint64_t sequenceId{0};
    std::size_t pipelineSize{0};
    std::size_t pipelineCapacity{0};
    std::uint64_t droppedSamples{0};
    std::size_t watchedAdapterEvents{0};
    std::chrono::milliseconds samplingInterval{1000};

    hardware::SystemMemorySnapshot systemMemory{};
    UnifiedMemorySummary unified{};
    bool anySystemRamLow{false};
    bool anySystemCommitLow{false};
    std::vector<AdapterViewModel> adapters;

    std::vector<double> systemRamHistoryPct;
    std::vector<double> commitHistoryPct;
    std::vector<double> combinedActiveHistoryPct;
    std::vector<double> gpuLocalHistoryPct;

    std::uint32_t selectedAdapterIndex{0};
    std::uint32_t expIterations{20};
    std::uint32_t expBufferSizeKb{512};
    std::uint32_t expWorkingSetBuffers{4};
    bool experimentRunning{false};
    std::string experimentStatus{"Ready to run D3D12 resource experiment."};
    std::optional<graphics::ExperimentExecutionResult> latestExperiment;
    std::vector<optimization::StoredBenchmarkRecord> history;

    bool serviceConnected{false};
    std::string serviceStatus{"Direct native core active (optional service host offline)"};
    std::string dbPath;
    std::string statusBanner{"Live read-only telemetry active."};
};

/// Thread-safe backend coordinator driving Task Manager-style telemetry history,
/// combined RAM + VRAM topology, D3D12 experiments, SQLite persistence, and service IPC.
class UiController {
public:
    using WakeUiCallback = std::function<void()>;

    explicit UiController(WakeUiCallback wakeUi);
    ~UiController();

    UiController(const UiController&) = delete;
    UiController& operator=(const UiController&) = delete;

    void Initialize();
    void Shutdown();

    [[nodiscard]] UiRenderSnapshot Snapshot() const;

    void SetActiveSection(UiSection section);
    void SelectAdapterSection(std::uint32_t adapterIndex);
    void SelectTargetAdapter(std::uint32_t adapterIndex);
    void SetActiveProfile(const std::string& profileName);
    void SetExperimentIterations(std::uint32_t iterations);
    void SetExperimentBufferKb(std::uint32_t sizeKb);
    void TriggerImmediateRefresh();
    void StartExperimentAsync();
    void PingServiceAsync();
    void ResetSafetyFallback();

private:
    struct AdapterHistorySeries {
        hardware::AdapterLuid luid{};
        std::uint32_t adapterIndex{0};
        std::deque<double> localPct;
        std::deque<double> nonLocalPct;
    };

    void ReloadHistoryLocked();
    void RecordHistoryLocked(const monitoring::TelemetrySnapshot& snap, const UnifiedMemorySummary& unified);
    void RebuildEvaluationsLocked(bool appendHistory);
    void NotifyUi();

    WakeUiCallback wakeUi_;
    hardware::DxgiD3d12HardwareProbe probe_;
    monitoring::BoundedTelemetryPipeline pipeline_;
    monitoring::TelemetryCollector collector_;
    monitoring::DxgiBudgetWatcher budgetWatcher_;

    mutable std::mutex mutex_;
    UiSection activeSection_{UiSection::UnifiedMemory};
    optimization::ProfileManager profiles_;
    memory::PressureDetector detector_;
    memory::PolicyEngine policy_;
    std::shared_ptr<safety::SafetyController> safetyController_;
    std::unique_ptr<optimization::SqliteBenchmarkStore> store_;
    std::string dbPath_;

    std::vector<hardware::AdapterStaticInfo> staticAdapters_;
    std::optional<monitoring::TelemetrySnapshot> latestTelemetry_;
    UnifiedMemorySummary unifiedSummary_{};
    std::vector<AdapterViewModel> adapterViews_;

    std::deque<double> systemRamHistory_;
    std::deque<double> commitHistory_;
    std::deque<double> combinedActiveHistory_;
    std::deque<double> gpuLocalHistory_;
    std::vector<AdapterHistorySeries> adapterHistories_;

    std::uint32_t selectedAdapterIndex_{0};
    std::uint32_t expIterations_{20};
    std::uint32_t expBufferSizeKb_{512};
    std::uint32_t expWorkingSetBuffers_{4};
    std::atomic<bool> experimentRunning_{false};
    std::string experimentStatus_{"Ready to benchmark committed vs placed-heap reuse."};
    std::optional<graphics::ExperimentExecutionResult> latestExperiment_;
    std::vector<optimization::StoredBenchmarkRecord> history_;

    bool serviceConnected_{false};
    std::string serviceStatus_{"Direct native core active (optional service host offline)"};
    std::string statusBanner_{"Live read-only telemetry active."};

    std::jthread experimentWorker_;
    std::jthread serviceWorker_;
};

}  // namespace unifierram::ui
