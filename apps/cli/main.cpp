#include <windows.h>
#include <psapi.h>

#include "apps/service/ipc_protocol.hpp"
#include "apps/service/named_pipe_ipc.hpp"
#include "core/graphics/d3d12_experiment.hpp"
#include "core/hardware/adapter_discovery.hpp"
#include "core/memory/policy_engine.hpp"
#include "core/memory/pressure_detector.hpp"
#include "core/monitoring/telemetry_collector.hpp"
#include "core/monitoring/telemetry_pipeline.hpp"
#include "core/optimization/benchmark_lab.hpp"
#include "core/optimization/profiles.hpp"
#include "core/optimization/telemetry_store.hpp"
#include "core/safety/com_utils.hpp"
#include "core/safety/safety_controller.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace unifierram;

void PrintUsage() {
    std::cout
        << "unifierRam CLI (Core Telemetry, Policy & D3D12 Experiment Runner)\n"
        << "Usage:\n"
        << "  unifierRam_cli.exe [--inventory] [--profile <Balanced|Gaming|Productivity|AI>]\n"
        << "  unifierRam_cli.exe --monitor <seconds> [--interval-ms <ms>] [--profile <name>]\n"
        << "  unifierRam_cli.exe --experiment [--adapter <idx>] [--iterations <n>] [--size-kb <kb>]\n"
        << "                     [--buffers <n>] [--profile <name>] [--db <path>]\n"
        << "  unifierRam_cli.exe --history [--db <path>]\n"
        << "  unifierRam_cli.exe --benchmark-overhead [--duration <sec>] [--interval-ms <ms>]\n"
        << "  unifierRam_cli.exe --service-ping [--pipe <\\\\.\\pipe\\name>]\n"
        << "  unifierRam_cli.exe --service-snapshot [--pipe <\\\\.\\pipe\\name>]\n"
        << "  unifierRam_cli.exe --service-set-profile <name> [--pipe <\\\\.\\pipe\\name>]\n";
}

bool ParseUInt32(const char* text, std::uint32_t& outValue) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (end == text || *end != '\0') {
        return false;
    }
    outValue = static_cast<std::uint32_t>(parsed);
    return true;
}

void PrintSegmentSummary(const char* label, const hardware::SegmentBudgetInfo& seg) {
    if (!seg.supported) {
        std::cout << "  " << label << " Segment      : unsupported ("
                  << safety::FormatHResult(static_cast<HRESULT>(seg.hresult)) << ")\n";
        return;
    }
    const auto ratio = seg.UsageRatio();
    std::cout << "  " << label << " Segment      : usage " << safety::FormatBytes(seg.currentUsageBytes)
              << " / budget " << safety::FormatBytes(seg.budgetBytes);
    if (ratio.has_value()) {
        std::cout << " [" << std::fixed << std::setprecision(1) << (*ratio * 100.0) << "%]";
    }
    std::cout << "\n";
}

int RunInventory(const optimization::WorkloadProfile& profile) {
    hardware::DxgiD3d12HardwareProbe probe;
    hardware::SystemMemorySnapshot sys{};
    if (!probe.QuerySystemMemory(sys)) {
        std::cerr << "[ERROR] Failed to query system physical memory.\n";
        return 1;
    }

    std::vector<hardware::AdapterMemorySample> samples;
    std::vector<std::string> warnings;
    if (!probe.CaptureMemorySamples(true, samples, warnings)) {
        std::cerr << "[ERROR] Failed to enumerate DXGI adapters.\n";
        return 1;
    }

    memory::PressureDetector detector(profile.pressureThresholds);
    memory::PolicyEngine policy;
    const auto now = std::chrono::steady_clock::now();

    std::cout << "unifierRam Core Inventory | Profile: " << profile.name << "\n";
    std::cout << "==========================================================\n";
    std::cout << "System RAM: " << safety::FormatBytes(sys.availablePhysicalBytes)
              << " available / " << safety::FormatBytes(sys.totalPhysicalBytes)
              << " total (" << sys.memoryLoadPercent << "% load)\n\n";

    for (const auto& sample : samples) {
        const auto eval = detector.EvaluateAdapter(sample, sys, now, now);
        const auto rec = policy.Recommend(sample, sys, eval);

        std::cout << "Adapter [" << sample.adapterIndex << "] " << sample.description
                  << " (" << hardware::ToString(sample.kind) << ")\n";
        if (sample.d3d12Architecture.supported) {
            std::cout << "  D3D12 Architecture : "
                      << hardware::ToString(sample.d3d12Architecture.Classify())
                      << " [UMA=" << (sample.d3d12Architecture.uma ? "true" : "false")
                      << ", CacheCoherentUMA="
                      << (sample.d3d12Architecture.cacheCoherentUma ? "true" : "false")
                      << ", TBR=" << (sample.d3d12Architecture.tileBasedRenderer ? "true" : "false")
                      << ", IsolatedMMU=" << (sample.d3d12Architecture.isolatedMmu ? "true" : "false")
                      << "]\n";
        } else {
            std::cout << "  D3D12 Architecture : unsupported ("
                      << safety::FormatHResult(static_cast<HRESULT>(sample.d3d12Architecture.queryHresult))
                      << ")\n";
        }
        PrintSegmentSummary("Local", sample.localSegment);
        PrintSegmentSummary("Non-Local", sample.nonLocalSegment);
        std::cout << "  Pressure State     : " << memory::ToString(eval.level)
                  << " (validity: " << memory::ToString(eval.validity) << ")\n";
        std::cout << "  Advisory Action    : " << memory::ToString(rec.primaryAction)
                  << " | AllowSharedGrowth=" << (rec.allowSharedMemoryIncrease ? "true" : "false")
                  << "\n";
        std::cout << "  Reason             : " << rec.reason << "\n\n";
    }

    for (const auto& warn : warnings) {
        std::cerr << "[WARN] " << warn << "\n";
    }
    return 0;
}

int RunMonitor(
    const optimization::WorkloadProfile& profile,
    std::uint32_t seconds,
    std::uint32_t intervalMs) {
    hardware::DxgiD3d12HardwareProbe probe;
    monitoring::BoundedTelemetryPipeline pipeline(256);
    memory::PressureDetector detector(profile.pressureThresholds);
    memory::PolicyEngine policy;

    std::cout << "Monitoring for " << seconds << "s (requested interval " << intervalMs
              << "ms, profile " << profile.name << ")...\n";

    monitoring::TelemetryCollector collector(
        probe,
        pipeline,
        monitoring::CollectorConfig{std::chrono::milliseconds(intervalMs), true},
        [&](const monitoring::TelemetrySnapshot& snap) {
            const auto now = std::chrono::steady_clock::now();
            std::cout << "[Seq #" << snap.sequenceId << "] RAM avail: "
                      << safety::FormatBytes(snap.systemMemory.availablePhysicalBytes) << "\n";
            for (const auto& adapter : snap.adapters) {
                const auto eval =
                    detector.EvaluateAdapter(adapter, snap.systemMemory, snap.capturedAtSteady, now);
                const auto rec = policy.Recommend(adapter, snap.systemMemory, eval);
                std::cout << "  [" << adapter.adapterIndex << "] " << adapter.description
                          << " -> " << memory::ToString(eval.level)
                          << " | " << memory::ToString(rec.primaryAction) << "\n";
            }
        });

    collector.Start();
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    collector.Stop();

    std::cout << "Captured " << pipeline.Size() << " snapshots (dropped "
              << pipeline.DroppedCount() << ").\n";
    return 0;
}

void PrintRunStats(const char* label, const optimization::RunStatistics& stats) {
    std::cout << "  " << label << " (" << stats.sampleCount << " runs):\n"
              << std::fixed << std::setprecision(3)
              << "    Avg / Min / Max  : " << stats.avgMs << " ms / " << stats.minMs << " ms / "
              << stats.maxMs << " ms\n"
              << "    P50 / P95 / P99    : " << stats.p50Ms << " ms / " << stats.p95Ms << " ms / "
              << stats.p99Ms << " ms\n"
              << std::setprecision(1)
              << "    Est FPS (Avg / 1%): " << stats.estimatedAvgFps << " / "
              << stats.estimated1PercentLowFps << "\n"
              << "    Peak Local / NonLoc: " << safety::FormatBytes(stats.peakLocalUsageBytes)
              << " / " << safety::FormatBytes(stats.peakNonLocalUsageBytes) << "\n";
}

int RunExperiment(
    const optimization::WorkloadProfile& profile,
    std::uint32_t adapterIndex,
    std::uint32_t iterations,
    std::uint32_t sizeKb,
    std::uint32_t buffers,
    const std::string& dbPath) {
    hardware::DxgiD3d12HardwareProbe probe;
    safety::SafetyController safetyController(profile.safetyConfig);
    graphics::D3d12ExperimentRunner runner;

    graphics::ExperimentConfig cfg{};
    cfg.targetAdapterIndex = adapterIndex;
    cfg.iterations = iterations;
    cfg.bufferSizeBytes = static_cast<std::uint64_t>(sizeKb) * 1024ULL;
    cfg.workingSetBuffers = buffers;
    cfg.profileName = profile.name;

    std::cout << "Running D3D12 experiment on Adapter [" << adapterIndex
              << "] (iterations=" << iterations << ", buffer=" << sizeKb
              << " KiB, workingSet=" << buffers << ", profile=" << profile.name << ")...\n";

    const auto result = runner.Run(cfg, probe, safetyController);
    if (!result.success) {
        std::cerr << "[FALLBACK] Experiment did not complete: " << result.statusMessage << "\n";
        return 1;
    }

    const auto& comp = result.comparison;
    std::cout << "\nAdapter : " << comp.adapterDescription
              << " [" << hardware::ToString(comp.architecture.Classify()) << "]\n";
    PrintRunStats("Baseline (Committed)", comp.baseline);
    PrintRunStats("Optimized (Placed Reuse)", comp.optimized);
    std::cout << std::fixed << std::setprecision(2)
              << "  Avg Delta          : " << comp.avgLatencyDeltaPercent << "%\n"
              << "  P99 Delta          : " << comp.p99LatencyDeltaPercent << "%\n"
              << "  Regression Flag    : " << (comp.regressionDetected ? "YES" : "NO") << "\n"
              << "  Verdict            : " << comp.verdict << "\n";

    if (!dbPath.empty()) {
        optimization::SqliteBenchmarkStore store(dbPath);
        std::string dbError;
        if (!store.OpenAndMigrate(dbError) || !store.SaveBenchmark(comp, dbError)) {
            std::cerr << "[WARN] Failed to save benchmark to SQLite (" << dbPath << "): "
                      << dbError << "\n";
            return 1;
        }
        std::cout << "  Saved benchmark record to " << dbPath << "\n";
    }
    return 0;
}

int PrintHistory(const std::string& dbPath) {
    optimization::SqliteBenchmarkStore store(dbPath);
    std::string err;
    if (!store.OpenAndMigrate(err)) {
        std::cerr << "[ERROR] Failed to open SQLite store: " << err << "\n";
        return 1;
    }

    const auto rows = store.ListRecentBenchmarks(20, err);
    if (!err.empty()) {
        std::cerr << "[ERROR] Query failed: " << err << "\n";
        return 1;
    }
    if (rows.empty()) {
        std::cout << "No benchmark runs recorded in " << dbPath << ".\n";
        return 0;
    }

    std::cout << "Recent Benchmark Runs (" << dbPath << "):\n";
    for (const auto& row : rows) {
        std::cout << "  #" << row.id << " [" << row.recordedAtUtc << "] "
                  << row.adapterDescription << " (" << row.profileName << ") | "
                  << std::fixed << std::setprecision(3)
                  << "base=" << row.baselineAvgMs << "ms, opt=" << row.optimizedAvgMs
                  << "ms (" << std::setprecision(2) << row.avgLatencyDeltaPercent << "%) | "
                  << row.verdict << "\n";
    }
    return 0;
}

std::uint64_t FileTimeToTicks100Ns(const FILETIME& ft) noexcept {
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return uli.QuadPart;
}

int RunOverheadCheck(
    const optimization::WorkloadProfile& profile,
    std::uint32_t seconds,
    std::uint32_t intervalMs) {
    hardware::DxgiD3d12HardwareProbe probe;
    monitoring::BoundedTelemetryPipeline pipeline(256);
    memory::PressureDetector detector(profile.pressureThresholds);
    memory::PolicyEngine policy;

    // Warm up D3D12 architecture cache once before measuring steady-state idle overhead.
    (void)probe;
    monitoring::TelemetryCollector collector(
        probe,
        pipeline,
        monitoring::CollectorConfig{std::chrono::milliseconds(intervalMs), true},
        [&](const monitoring::TelemetrySnapshot& snap) {
            const auto now = std::chrono::steady_clock::now();
            const auto evals = detector.EvaluateSnapshot(snap, now);
            for (std::size_t i = 0; i < evals.size(); ++i) {
                (void)policy.Recommend(snap.adapters[i], snap.systemMemory, evals[i]);
            }
        });
    (void)collector.CollectOnce();

    FILETIME createStart{}, exitStart{}, kernelStart{}, userStart{};
    FILETIME createEnd{}, exitEnd{}, kernelEnd{}, userEnd{};
    GetProcessTimes(GetCurrentProcess(), &createStart, &exitStart, &kernelStart, &userStart);
    const auto wallStart = std::chrono::steady_clock::now();

    collector.Start();
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    collector.Stop();

    const auto wallEnd = std::chrono::steady_clock::now();
    GetProcessTimes(GetCurrentProcess(), &createEnd, &exitEnd, &kernelEnd, &userEnd);

    SYSTEM_INFO sysInfo{};
    GetSystemInfo(&sysInfo);
    const std::uint32_t logicalCpus = (sysInfo.dwNumberOfProcessors > 0) ? sysInfo.dwNumberOfProcessors : 1;

    const double wallMs = std::chrono::duration<double, std::milli>(wallEnd - wallStart).count();
    const double procCpuMs =
        static_cast<double>(
            (FileTimeToTicks100Ns(kernelEnd) - FileTimeToTicks100Ns(kernelStart)) +
            (FileTimeToTicks100Ns(userEnd) - FileTimeToTicks100Ns(userStart))) /
        10000.0;
    const double cpuPct = (wallMs > 0.0) ? ((procCpuMs / (wallMs * logicalCpus)) * 100.0) : 0.0;

    PROCESS_MEMORY_COUNTERS pmc{};
    const bool memOk = K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)) != FALSE;

    std::cout << "unifierRam Idle Monitoring Overhead Measurement\n"
              << "===============================================\n"
              << std::fixed << std::setprecision(3)
              << "  Duration / Interval : " << seconds << "s / " << collector.Interval().count() << "ms\n"
              << "  Snapshots Captured  : " << pipeline.Size() << " (dropped " << pipeline.DroppedCount() << ")\n"
              << "  Process CPU Time    : " << procCpuMs << " ms across " << logicalCpus << " logical CPUs\n"
              << "  Avg Idle CPU Usage  : " << cpuPct << "% (target < 1.000%)\n";
    if (memOk) {
        std::cout << "  Working Set RAM     : " << safety::FormatBytes(pmc.WorkingSetSize) << "\n"
                  << "  Peak Working Set    : " << safety::FormatBytes(pmc.PeakWorkingSetSize)
                  << " (target < 100 MiB)\n";
    }
    return 0;
}

std::wstring AsciiToWide(std::string_view input) {
    std::wstring out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back(static_cast<wchar_t>(ch));
    }
    return out;
}

int RunServiceCommand(
    const std::wstring& pipeName,
    service::IpcCommand command,
    const std::string& payload) {
    service::NamedPipeIpcClient client(pipeName);
    service::IpcResponseFrame resp{};
    std::string err;
    if (!client.SendRequest(command, payload, resp, err)) {
        std::cerr << "[ERROR] IPC request failed: " << err << "\n";
        return 1;
    }
    if (resp.status != service::IpcStatus::Ok) {
        std::cerr << "[ERROR] Service rejected command (status "
                  << static_cast<int>(resp.status) << "): " << resp.payload << "\n";
        return 1;
    }
    std::cout << resp.payload << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);

    enum class Mode {
        Inventory,
        Monitor,
        Experiment,
        History,
        BenchmarkOverhead,
        ServicePing,
        ServiceSnapshot,
        ServiceSetProfile
    };
    Mode mode = Mode::Inventory;
    std::string profileName = "Balanced";
    std::string targetServiceProfile;
    std::wstring pipeName = L"\\\\.\\pipe\\unifierRam_telemetry_v1";
    std::uint32_t monitorSeconds = 5;
    std::uint32_t durationSeconds = 4;
    std::uint32_t intervalMs = 1000;
    std::uint32_t adapterIndex = 0;
    std::uint32_t iterations = 30;
    std::uint32_t sizeKb = 1024;
    std::uint32_t buffers = 4;
    std::string dbPath;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        }
        if (arg == "--inventory") {
            mode = Mode::Inventory;
        } else if (arg == "--monitor" && i + 1 < argc) {
            mode = Mode::Monitor;
            if (!ParseUInt32(argv[++i], monitorSeconds) || monitorSeconds == 0) {
                std::cerr << "Invalid --monitor seconds.\n";
                return 1;
            }
        } else if (arg == "--benchmark-overhead") {
            mode = Mode::BenchmarkOverhead;
        } else if (arg == "--service-ping") {
            mode = Mode::ServicePing;
        } else if (arg == "--service-snapshot") {
            mode = Mode::ServiceSnapshot;
        } else if (arg == "--service-set-profile" && i + 1 < argc) {
            mode = Mode::ServiceSetProfile;
            targetServiceProfile = argv[++i];
        } else if (arg == "--pipe" && i + 1 < argc) {
            pipeName = AsciiToWide(argv[++i]);
        } else if (arg == "--duration" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], durationSeconds) || durationSeconds == 0) {
                std::cerr << "Invalid --duration seconds.\n";
                return 1;
            }
        } else if (arg == "--interval-ms" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], intervalMs)) {
                std::cerr << "Invalid --interval-ms value.\n";
                return 1;
            }
        } else if (arg == "--experiment") {
            mode = Mode::Experiment;
        } else if (arg == "--adapter" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], adapterIndex)) {
                std::cerr << "Invalid --adapter index.\n";
                return 1;
            }
        } else if (arg == "--iterations" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], iterations)) {
                std::cerr << "Invalid --iterations count.\n";
                return 1;
            }
        } else if (arg == "--size-kb" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], sizeKb)) {
                std::cerr << "Invalid --size-kb value.\n";
                return 1;
            }
        } else if (arg == "--buffers" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], buffers)) {
                std::cerr << "Invalid --buffers value.\n";
                return 1;
            }
        } else if (arg == "--profile" && i + 1 < argc) {
            profileName = argv[++i];
        } else if (arg == "--db" && i + 1 < argc) {
            dbPath = argv[++i];
        } else if (arg == "--history") {
            mode = Mode::History;
        } else {
            std::cerr << "Unknown or incomplete argument: " << arg << "\n";
            PrintUsage();
            return 1;
        }
    }

    unifierram::optimization::ProfileManager profiles;
    if (!profiles.SetActiveProfileByName(profileName)) {
        std::cerr << "Unknown profile '" << profileName
                  << "'. Expected Balanced, Gaming, Productivity, or AI.\n";
        return 1;
    }

    switch (mode) {
        case Mode::Monitor:
            return RunMonitor(profiles.ActiveProfile(), monitorSeconds, intervalMs);
        case Mode::Experiment:
            return RunExperiment(
                profiles.ActiveProfile(), adapterIndex, iterations, sizeKb, buffers, dbPath);
        case Mode::History:
            return PrintHistory(dbPath.empty() ? "unifierRam.db" : dbPath);
        case Mode::BenchmarkOverhead:
            return RunOverheadCheck(profiles.ActiveProfile(), durationSeconds, intervalMs);
        case Mode::ServicePing:
            return RunServiceCommand(pipeName, service::IpcCommand::Ping, "");
        case Mode::ServiceSnapshot:
            return RunServiceCommand(pipeName, service::IpcCommand::GetSnapshot, "");
        case Mode::ServiceSetProfile:
            return RunServiceCommand(pipeName, service::IpcCommand::SetProfile, targetServiceProfile);
        case Mode::Inventory:
        default:
            return RunInventory(profiles.ActiveProfile());
    }
}
