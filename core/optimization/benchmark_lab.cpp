#include "core/optimization/benchmark_lab.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <sstream>

namespace unifierram::optimization {
namespace {

[[nodiscard]] double PercentileFromSorted(
    const std::vector<double>& sorted,
    double quantile) noexcept {
    if (sorted.empty()) {
        return 0.0;
    }
    const double clamped = std::clamp(quantile, 0.0, 1.0);
    const double exactIdx = clamped * static_cast<double>(sorted.size() - 1);
    const auto lower = static_cast<std::size_t>(std::floor(exactIdx));
    const auto upper = static_cast<std::size_t>(std::ceil(exactIdx));
    if (lower == upper) {
        return sorted[lower];
    }
    const double frac = exactIdx - static_cast<double>(lower);
    return sorted[lower] + (sorted[upper] - sorted[lower]) * frac;
}

[[nodiscard]] double SafeMsToFps(double ms) noexcept {
    return (ms > 1e-6) ? (1000.0 / ms) : 0.0;
}

[[nodiscard]] double ComputeDeltaPercent(double baseline, double optimized) noexcept {
    if (baseline <= 1e-9) {
        return 0.0;
    }
    return ((optimized - baseline) / baseline) * 100.0;
}

[[nodiscard]] std::string FormatSignedPercent(double delta) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    if (delta > 0.0) {
        oss << "+";
    }
    oss << delta << "%";
    return oss.str();
}

}  // namespace

RunStatistics BenchmarkLab::SummarizeRun(const std::vector<BenchmarkSample>& samples) {
    RunStatistics stats{};
    if (samples.empty()) {
        return stats;
    }

    std::vector<double> durations;
    durations.reserve(samples.size());
    double sum = 0.0;

    for (const auto& s : samples) {
        const double ms = std::max(0.0, s.durationMs);
        durations.push_back(ms);
        sum += ms;
        stats.peakLocalUsageBytes = std::max(stats.peakLocalUsageBytes, s.localUsageBytes);
        stats.peakNonLocalUsageBytes = std::max(stats.peakNonLocalUsageBytes, s.nonLocalUsageBytes);
    }

    std::sort(durations.begin(), durations.end());

    stats.sampleCount = durations.size();
    stats.avgMs = sum / static_cast<double>(durations.size());
    stats.minMs = durations.front();
    stats.p50Ms = PercentileFromSorted(durations, 0.50);
    stats.p95Ms = PercentileFromSorted(durations, 0.95);
    stats.p99Ms = PercentileFromSorted(durations, 0.99);
    stats.p999Ms = PercentileFromSorted(durations, 0.999);
    stats.maxMs = durations.back();

    stats.estimatedAvgFps = SafeMsToFps(stats.avgMs);
    stats.estimated1PercentLowFps = SafeMsToFps(stats.p99Ms);
    stats.estimated01PercentLowFps = SafeMsToFps(stats.p999Ms);
    return stats;
}

BenchmarkComparison BenchmarkLab::Compare(
    std::string benchmarkName,
    std::string profileName,
    const hardware::AdapterStaticInfo& adapter,
    std::uint64_t bufferBytesPerIteration,
    std::uint32_t workingSetBuffers,
    const std::vector<BenchmarkSample>& baselineSamples,
    const std::vector<BenchmarkSample>& optimizedSamples) {
    BenchmarkComparison comp{};
    comp.benchmarkName = std::move(benchmarkName);
    comp.profileName = std::move(profileName);
    comp.adapterDescription = adapter.description;
    comp.adapterLuid = adapter.luid;
    comp.architecture = adapter.d3d12Architecture;
    comp.bufferBytesPerIteration = bufferBytesPerIteration;
    comp.workingSetBuffers = workingSetBuffers;
    comp.baseline = SummarizeRun(baselineSamples);
    comp.optimized = SummarizeRun(optimizedSamples);

    comp.avgLatencyDeltaPercent =
        ComputeDeltaPercent(comp.baseline.avgMs, comp.optimized.avgMs);
    comp.p99LatencyDeltaPercent =
        ComputeDeltaPercent(comp.baseline.p99Ms, comp.optimized.p99Ms);
    comp.peakLocalMemoryDeltaBytes =
        static_cast<std::int64_t>(comp.optimized.peakLocalUsageBytes) -
        static_cast<std::int64_t>(comp.baseline.peakLocalUsageBytes);

    // Report regressions transparently rather than hiding neutral/negative deltas.
    constexpr double kRegressionThresholdPercent = 2.0;
    const bool latencyRegressed = comp.avgLatencyDeltaPercent > kRegressionThresholdPercent;
    const bool tailRegressed = comp.p99LatencyDeltaPercent > 10.0 && comp.avgLatencyDeltaPercent > 0.0;
    comp.regressionDetected = latencyRegressed || tailRegressed;

    std::ostringstream verdict;
    if (comp.baseline.sampleCount == 0 || comp.optimized.sampleCount == 0) {
        verdict << "Incomplete benchmark data (missing samples)";
    } else if (comp.regressionDetected) {
        verdict << "Regression observed: avg latency " << FormatSignedPercent(comp.avgLatencyDeltaPercent)
                << ", p99 " << FormatSignedPercent(comp.p99LatencyDeltaPercent);
    } else if (comp.avgLatencyDeltaPercent < -2.0) {
        verdict << "Latency improved: avg " << FormatSignedPercent(comp.avgLatencyDeltaPercent)
                << ", p99 " << FormatSignedPercent(comp.p99LatencyDeltaPercent);
    } else {
        verdict << "Neutral latency difference: avg " << FormatSignedPercent(comp.avgLatencyDeltaPercent)
                << ", p99 " << FormatSignedPercent(comp.p99LatencyDeltaPercent);
    }
    comp.verdict = verdict.str();
    return comp;
}

}  // namespace unifierram::optimization
