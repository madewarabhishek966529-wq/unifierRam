#pragma once

#include "core/hardware/hardware_types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace unifierram::optimization {

struct BenchmarkSample {
    double durationMs{0.0};
    std::uint64_t localUsageBytes{0};
    std::uint64_t nonLocalUsageBytes{0};
};

struct RunStatistics {
    std::size_t sampleCount{0};
    double avgMs{0.0};
    double minMs{0.0};
    double p50Ms{0.0};
    double p95Ms{0.0};
    double p99Ms{0.0};
    double p999Ms{0.0};
    double maxMs{0.0};
    double estimatedAvgFps{0.0};
    double estimated1PercentLowFps{0.0};
    double estimated01PercentLowFps{0.0};
    std::uint64_t peakLocalUsageBytes{0};
    std::uint64_t peakNonLocalUsageBytes{0};
};

struct BenchmarkComparison {
    std::string benchmarkName;
    std::string profileName;
    std::string adapterDescription;
    hardware::AdapterLuid adapterLuid{};
    hardware::D3d12ArchitectureInfo architecture{};
    std::uint64_t bufferBytesPerIteration{0};
    std::uint32_t workingSetBuffers{0};
    RunStatistics baseline{};
    RunStatistics optimized{};
    double avgLatencyDeltaPercent{0.0};
    double p99LatencyDeltaPercent{0.0};
    std::int64_t peakLocalMemoryDeltaBytes{0};
    bool regressionDetected{false};
    std::string verdict;
};

/// Computes latency distributions and transparent baseline-vs-optimized comparisons.
class BenchmarkLab {
public:
    [[nodiscard]] static RunStatistics SummarizeRun(const std::vector<BenchmarkSample>& samples);

    [[nodiscard]] static BenchmarkComparison Compare(
        std::string benchmarkName,
        std::string profileName,
        const hardware::AdapterStaticInfo& adapter,
        std::uint64_t bufferBytesPerIteration,
        std::uint32_t workingSetBuffers,
        const std::vector<BenchmarkSample>& baselineSamples,
        const std::vector<BenchmarkSample>& optimizedSamples);
};

}  // namespace unifierram::optimization
