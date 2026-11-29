#include "apps/ui/ui_state.hpp"

#include <windows.h>

#include "apps/service/ipc_protocol.hpp"
#include "core/safety/com_utils.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>

namespace unifierram::ui {
namespace {

[[nodiscard]] std::string ResolveDefaultDatabasePath() {
    wchar_t localAppData[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        std::filesystem::path dir = std::filesystem::path(localAppData) / L"unifierRam";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (!ec) {
            return (dir / L"unifierRam.db").string();
        }
    }
    return "unifierRam_ui.db";
}

}  // namespace

UiController::UiController(WakeUiCallback wakeUi)
    : wakeUi_(std::move(wakeUi)),
      pipeline_(256),
      collector_(
          probe_,
          pipeline_,
          monitoring::CollectorConfig{std::chrono::milliseconds(1000), true},
          [this](const monitoring::TelemetrySnapshot& snap) {
              {
                  std::scoped_lock lock(mutex_);
                  latestTelemetry_ = snap;
                  RebuildEvaluationsLocked();
              }
              NotifyUi();
          }),
      budgetWatcher_([this]() { collector_.RequestImmediateSample(); }),
      safetyController_(std::make_shared<safety::SafetyController>(
          profiles_.ActiveProfile().safetyConfig)),
      dbPath_(ResolveDefaultDatabasePath()) {}

UiController::~UiController() {
    Shutdown();
}

void UiController::Initialize() {
    {
        std::scoped_lock lock(mutex_);
        store_ = std::make_unique<optimization::SqliteBenchmarkStore>(dbPath_, 200);
        std::string dbErr;
        if (store_->OpenAndMigrate(dbErr)) {
            if (const auto saved = store_->LoadSettings(dbErr); saved.has_value()) {
                (void)profiles_.SetActiveProfileByName(saved->activeProfileName);
            }
            ReloadHistoryLocked();
        } else {
            statusBanner_ = "SQLite history unavailable (" + dbErr + "); running in memory";
        }

        const auto& prof = profiles_.ActiveProfile();
        detector_ = memory::PressureDetector(prof.pressureThresholds);
        safetyController_ = std::make_shared<safety::SafetyController>(prof.safetyConfig);

        std::vector<std::string> warnings;
        (void)probe_.EnumerateAdapters(true, staticAdapters_, warnings);
    }

    (void)collector_.CollectOnce();
    collector_.Start();
    std::string watcherErr;
    (void)budgetWatcher_.Start(watcherErr);
    PingServiceAsync();
}

void UiController::Shutdown() {
    if (experimentWorker_.joinable()) {
        experimentWorker_.request_stop();
        experimentWorker_.join();
    }
    if (serviceWorker_.joinable()) {
        serviceWorker_.request_stop();
        serviceWorker_.join();
    }
    budgetWatcher_.Stop();
    collector_.Stop();
}

void UiController::NotifyUi() {
    if (wakeUi_) {
        wakeUi_();
    }
}

void UiController::ReloadHistoryLocked() {
    if (!store_) {
        return;
    }
    std::string err;
    history_ = store_->ListRecentBenchmarks(12, err);
}

void UiController::RebuildEvaluationsLocked() {
    adapterViews_.clear();
    if (!latestTelemetry_.has_value()) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto evals = detector_.EvaluateSnapshot(*latestTelemetry_, now);

    for (std::size_t i = 0; i < latestTelemetry_->adapters.size(); ++i) {
        AdapterViewModel vm{};
        vm.sample = latestTelemetry_->adapters[i];
        if (i < staticAdapters_.size() &&
            staticAdapters_[i].adapterIndex == vm.sample.adapterIndex) {
            vm.staticInfo = staticAdapters_[i];
        } else {
            vm.staticInfo.adapterIndex = vm.sample.adapterIndex;
            vm.staticInfo.description = vm.sample.description;
            vm.staticInfo.luid = vm.sample.luid;
            vm.staticInfo.kind = vm.sample.kind;
            vm.staticInfo.dedicatedVideoMemoryBytes = vm.sample.dedicatedVideoMemoryBytes;
            vm.staticInfo.dedicatedSystemMemoryBytes = vm.sample.dedicatedSystemMemoryBytes;
            vm.staticInfo.sharedSystemMemoryBytes = vm.sample.sharedSystemMemoryBytes;
            vm.staticInfo.d3d12Architecture = vm.sample.d3d12Architecture;
        }
        vm.pressure = evals[i];
        vm.recommendation =
            policy_.Recommend(vm.sample, latestTelemetry_->systemMemory, vm.pressure);
        adapterViews_.push_back(std::move(vm));
    }

    if (!adapterViews_.empty() && selectedAdapterIndex_ >= adapterViews_.size()) {
        selectedAdapterIndex_ = 0;
    }
}

UiRenderSnapshot UiController::Snapshot() const {
    std::scoped_lock lock(mutex_);
    UiRenderSnapshot snap{};
    snap.activeTab = activeTab_;

    const auto& prof = profiles_.ActiveProfile();
    snap.activeProfileName = prof.name;
    snap.activeProfileDescription = prof.description;
    snap.activeThresholds = prof.pressureThresholds;
    snap.activeSafetyConfig = safetyController_->Config();
    snap.safetyInFallback = safetyController_->IsInFallbackMode();
    snap.safetyFallbackReason = safetyController_->FallbackReason();
    snap.activeManagedBytes = safetyController_->ActiveManagedBytes();

    snap.pipelineSize = pipeline_.Size();
    snap.pipelineCapacity = pipeline_.Capacity();
    snap.droppedSamples = pipeline_.DroppedCount();
    snap.watchedAdapterEvents = budgetWatcher_.RegisteredAdapterCount();
    snap.samplingInterval = collector_.Interval();

    if (latestTelemetry_.has_value()) {
        snap.sequenceId = latestTelemetry_->sequenceId;
        snap.systemMemory = latestTelemetry_->systemMemory;
    }
    snap.adapters = adapterViews_;
    for (const auto& ad : snap.adapters) {
        snap.anySystemRamLow = snap.anySystemRamLow || ad.pressure.systemRamCriticallyLow;
        snap.anySystemCommitLow = snap.anySystemCommitLow || ad.pressure.systemCommitCriticallyLow;
    }

    snap.selectedAdapterIndex = selectedAdapterIndex_;
    snap.expIterations = expIterations_;
    snap.expBufferSizeKb = expBufferSizeKb_;
    snap.expWorkingSetBuffers = expWorkingSetBuffers_;
    snap.experimentRunning = experimentRunning_.load(std::memory_order_acquire);
    snap.experimentStatus = experimentStatus_;
    snap.latestExperiment = latestExperiment_;
    snap.history = history_;

    snap.serviceConnected = serviceConnected_;
    snap.serviceStatus = serviceStatus_;
    snap.dbPath = dbPath_;
    snap.statusBanner = statusBanner_;
    return snap;
}

void UiController::SetActiveTab(UiTab tab) {
    {
        std::scoped_lock lock(mutex_);
        activeTab_ = tab;
    }
    NotifyUi();
}

void UiController::SetActiveProfile(const std::string& profileName) {
    {
        std::scoped_lock lock(mutex_);
        if (!profiles_.SetActiveProfileByName(profileName)) {
            return;
        }
        const auto& prof = profiles_.ActiveProfile();
        detector_ = memory::PressureDetector(prof.pressureThresholds);
        if (!experimentRunning_.load(std::memory_order_acquire)) {
            safetyController_ = std::make_shared<safety::SafetyController>(prof.safetyConfig);
        }
        if (store_) {
            std::string err;
            (void)store_->SaveSettings(
                optimization::AppSettings{prof.name, static_cast<std::uint32_t>(collector_.Interval().count())},
                err);
        }
        RebuildEvaluationsLocked();
        statusBanner_ = "Switched active profile to " + prof.name + ".";
    }
    NotifyUi();
}

void UiController::SelectAdapter(std::uint32_t adapterIndex) {
    {
        std::scoped_lock lock(mutex_);
        selectedAdapterIndex_ = adapterIndex;
    }
    NotifyUi();
}

void UiController::SetExperimentIterations(std::uint32_t iterations) {
    {
        std::scoped_lock lock(mutex_);
        expIterations_ = std::clamp<std::uint32_t>(iterations, 4, 200);
    }
    NotifyUi();
}

void UiController::SetExperimentBufferKb(std::uint32_t sizeKb) {
    {
        std::scoped_lock lock(mutex_);
        expBufferSizeKb_ = std::clamp<std::uint32_t>(sizeKb, 64, 16384);
    }
    NotifyUi();
}

void UiController::TriggerImmediateRefresh() {
    collector_.RequestImmediateSample();
}

void UiController::StartExperimentAsync() {
    if (experimentRunning_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    graphics::ExperimentConfig cfg{};
    {
        std::scoped_lock lock(mutex_);
        cfg.targetAdapterIndex = selectedAdapterIndex_;
        cfg.iterations = expIterations_;
        cfg.bufferSizeBytes = static_cast<std::uint64_t>(expBufferSizeKb_) * 1024ULL;
        cfg.workingSetBuffers = expWorkingSetBuffers_;
        cfg.profileName = profiles_.ActiveProfile().name;
        experimentStatus_ = "Running D3D12 experiment on Adapter [" +
                            std::to_string(cfg.targetAdapterIndex) + "]...";
    }
    NotifyUi();

    if (experimentWorker_.joinable()) {
        experimentWorker_.join();
    }

    experimentWorker_ = std::jthread([this, cfg](std::stop_token /*token*/) {
        graphics::D3d12ExperimentRunner runner;
        std::shared_ptr<safety::SafetyController> controllerRef;
        {
            std::scoped_lock lock(mutex_);
            controllerRef = safetyController_;
        }

        const auto result = runner.Run(cfg, probe_, *controllerRef);

        {
            std::scoped_lock lock(mutex_);
            latestExperiment_ = result;
            experimentStatus_ = result.success
                                    ? result.comparison.verdict
                                    : ("Fallback: " + result.statusMessage);
            if (result.success && store_) {
                std::string err;
                if (store_->SaveBenchmark(result.comparison, err)) {
                    ReloadHistoryLocked();
                }
            }
            statusBanner_ = result.success
                                ? ("Experiment finished: " + result.comparison.verdict)
                                : ("Experiment blocked/fallback: " + result.statusMessage);
        }

        experimentRunning_.store(false, std::memory_order_release);
        collector_.RequestImmediateSample();
        NotifyUi();
    });
}

void UiController::PingServiceAsync() {
    if (serviceWorker_.joinable()) {
        serviceWorker_.join();
    }

    serviceWorker_ = std::jthread([this](std::stop_token /*token*/) {
        service::NamedPipeIpcClient client(L"\\\\.\\pipe\\unifierRam_telemetry_v1");
        service::IpcResponseFrame resp{};
        std::string err;
        const bool ok = client.SendRequest(service::IpcCommand::Ping, "", resp, err);

        {
            std::scoped_lock lock(mutex_);
            if (ok && resp.status == service::IpcStatus::Ok) {
                serviceConnected_ = true;
                serviceStatus_ = "Connected (" + resp.payload + " via ACL pipe)";
            } else {
                serviceConnected_ = false;
                serviceStatus_ = "Service offline — direct native core active";
            }
        }
        NotifyUi();
    });
}

void UiController::ResetSafetyFallback() {
    {
        std::scoped_lock lock(mutex_);
        safetyController_->ClearFallback();
        statusBanner_ = "Safety controller fallback cleared.";
    }
    NotifyUi();
}

}  // namespace unifierram::ui
