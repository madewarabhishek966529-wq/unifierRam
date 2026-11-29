#pragma once

#include "core/optimization/benchmark_lab.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace unifierram::optimization {

struct StoredBenchmarkRecord {
    std::int64_t id{0};
    std::string recordedAtUtc;
    std::string benchmarkName;
    std::string profileName;
    std::string adapterDescription;
    bool uma{false};
    bool cacheCoherentUma{false};
    std::uint64_t bufferBytesPerIteration{0};
    std::size_t sampleCount{0};
    double baselineAvgMs{0.0};
    double optimizedAvgMs{0.0};
    double baselineP99Ms{0.0};
    double optimizedP99Ms{0.0};
    double avgLatencyDeltaPercent{0.0};
    bool regressionDetected{false};
    std::string verdict;
};

struct AppSettings {
    std::string activeProfileName{"Balanced"};
    std::uint32_t monitoringIntervalMs{1000};
};

/// SQLite-backed persistence for settings and bounded benchmark history using winsqlite3.
class SqliteBenchmarkStore {
public:
    explicit SqliteBenchmarkStore(
        std::string dbPath,
        std::size_t maxRetainedRuns = 500);
    ~SqliteBenchmarkStore();

    SqliteBenchmarkStore(const SqliteBenchmarkStore&) = delete;
    SqliteBenchmarkStore& operator=(const SqliteBenchmarkStore&) = delete;

    [[nodiscard]] bool OpenAndMigrate(std::string& outError);
    void Close() noexcept;

    [[nodiscard]] bool SaveSettings(const AppSettings& settings, std::string& outError);
    [[nodiscard]] std::optional<AppSettings> LoadSettings(std::string& outError);

    [[nodiscard]] bool SaveBenchmark(
        const BenchmarkComparison& comparison,
        std::string& outError);

    [[nodiscard]] std::vector<StoredBenchmarkRecord> ListRecentBenchmarks(
        std::size_t limit,
        std::string& outError);

    [[nodiscard]] std::size_t MaxRetainedRuns() const noexcept;

private:
    bool EnforceRetentionBound(std::string& outError);

    std::string dbPath_;
    std::size_t maxRetainedRuns_;
    void* dbHandle_{nullptr};
};

}  // namespace unifierram::optimization
