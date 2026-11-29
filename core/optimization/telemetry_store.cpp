#include "core/optimization/telemetry_store.hpp"

#include "core/safety/safety_limits.hpp"

#include <winsqlite/winsqlite3.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace unifierram::optimization {
namespace {

struct StmtGuard {
    sqlite3_stmt* stmt{nullptr};
    ~StmtGuard() {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
        }
    }
};

[[nodiscard]] std::string CurrentUtcIso8601() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t raw = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_s(&utc, &raw);
    std::ostringstream oss;
    oss << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

[[nodiscard]] std::string ReadColumnText(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    if (txt == nullptr) {
        return {};
    }
    return reinterpret_cast<const char*>(txt);
}

bool ExecSql(sqlite3* db, const char* sql, std::string& outError) {
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        outError = (errMsg != nullptr) ? errMsg : sqlite3_errmsg(db);
        if (errMsg != nullptr) {
            sqlite3_free(errMsg);
        }
        return false;
    }
    return true;
}

}  // namespace

SqliteBenchmarkStore::SqliteBenchmarkStore(std::string dbPath, std::size_t maxRetainedRuns)
    : dbPath_(std::move(dbPath)),
      maxRetainedRuns_(std::clamp<std::size_t>(maxRetainedRuns, 1, 10000)) {}

SqliteBenchmarkStore::~SqliteBenchmarkStore() {
    Close();
}

std::size_t SqliteBenchmarkStore::MaxRetainedRuns() const noexcept {
    return maxRetainedRuns_;
}

void SqliteBenchmarkStore::Close() noexcept {
    if (dbHandle_ != nullptr) {
        sqlite3_close(static_cast<sqlite3*>(dbHandle_));
        dbHandle_ = nullptr;
    }
}

bool SqliteBenchmarkStore::OpenAndMigrate(std::string& outError) {
    Close();
    if (dbPath_.empty()) {
        outError = "Database path must not be empty";
        return false;
    }

    sqlite3* db = nullptr;
    const int rc = sqlite3_open_v2(
        dbPath_.c_str(),
        &db,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
        nullptr);
    if (rc != SQLITE_OK || db == nullptr) {
        outError = (db != nullptr) ? sqlite3_errmsg(db) : "sqlite3_open_v2 failed";
        if (db != nullptr) {
            sqlite3_close(db);
        }
        return false;
    }

    dbHandle_ = db;

    const char* kSchemaSql = R"sql(
        PRAGMA journal_mode=WAL;
        CREATE TABLE IF NOT EXISTS settings (
            id INTEGER PRIMARY KEY CHECK (id = 1),
            active_profile TEXT NOT NULL,
            monitoring_interval_ms INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS benchmark_runs (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            recorded_at_utc TEXT NOT NULL,
            benchmark_name TEXT NOT NULL,
            profile_name TEXT NOT NULL,
            adapter_description TEXT NOT NULL,
            uma INTEGER NOT NULL,
            cache_coherent_uma INTEGER NOT NULL,
            buffer_bytes INTEGER NOT NULL,
            sample_count INTEGER NOT NULL,
            baseline_avg_ms REAL NOT NULL,
            optimized_avg_ms REAL NOT NULL,
            baseline_p99_ms REAL NOT NULL,
            optimized_p99_ms REAL NOT NULL,
            avg_delta_percent REAL NOT NULL,
            regression_detected INTEGER NOT NULL,
            verdict TEXT NOT NULL
        );
    )sql";

    return ExecSql(db, kSchemaSql, outError);
}

bool SqliteBenchmarkStore::SaveSettings(const AppSettings& settings, std::string& outError) {
    auto* db = static_cast<sqlite3*>(dbHandle_);
    if (db == nullptr) {
        outError = "Database is not open";
        return false;
    }

    const auto clampedInterval = static_cast<sqlite3_int64>(
        safety::ClampSamplingInterval(std::chrono::milliseconds(settings.monitoringIntervalMs))
            .count());

    const char* kUpsertSql = R"sql(
        INSERT INTO settings (id, active_profile, monitoring_interval_ms)
        VALUES (1, ?1, ?2)
        ON CONFLICT(id) DO UPDATE SET
            active_profile = excluded.active_profile,
            monitoring_interval_ms = excluded.monitoring_interval_ms;
    )sql";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db, kUpsertSql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }

    sqlite3_bind_text(
        guard.stmt,
        1,
        settings.activeProfileName.c_str(),
        static_cast<int>(settings.activeProfileName.size()),
        SQLITE_TRANSIENT);
    sqlite3_bind_int64(guard.stmt, 2, clampedInterval);

    if (sqlite3_step(guard.stmt) != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    return true;
}

std::optional<AppSettings> SqliteBenchmarkStore::LoadSettings(std::string& outError) {
    auto* db = static_cast<sqlite3*>(dbHandle_);
    if (db == nullptr) {
        outError = "Database is not open";
        return std::nullopt;
    }

    const char* kSelectSql =
        "SELECT active_profile, monitoring_interval_ms FROM settings WHERE id = 1;";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db, kSelectSql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return std::nullopt;
    }

    const int stepRc = sqlite3_step(guard.stmt);
    if (stepRc == SQLITE_DONE) {
        return std::nullopt;
    }
    if (stepRc != SQLITE_ROW) {
        outError = sqlite3_errmsg(db);
        return std::nullopt;
    }

    AppSettings loaded{};
    loaded.activeProfileName = ReadColumnText(guard.stmt, 0);
    loaded.monitoringIntervalMs = static_cast<std::uint32_t>(sqlite3_column_int64(guard.stmt, 1));
    return loaded;
}

bool SqliteBenchmarkStore::SaveBenchmark(
    const BenchmarkComparison& comparison,
    std::string& outError) {
    auto* db = static_cast<sqlite3*>(dbHandle_);
    if (db == nullptr) {
        outError = "Database is not open";
        return false;
    }

    const char* kInsertSql = R"sql(
        INSERT INTO benchmark_runs (
            recorded_at_utc, benchmark_name, profile_name, adapter_description,
            uma, cache_coherent_uma, buffer_bytes, sample_count,
            baseline_avg_ms, optimized_avg_ms, baseline_p99_ms, optimized_p99_ms,
            avg_delta_percent, regression_detected, verdict
        ) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15);
    )sql";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db, kInsertSql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }

    const std::string timestamp = CurrentUtcIso8601();
    sqlite3_bind_text(guard.stmt, 1, timestamp.c_str(), static_cast<int>(timestamp.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(guard.stmt, 2, comparison.benchmarkName.c_str(), static_cast<int>(comparison.benchmarkName.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(guard.stmt, 3, comparison.profileName.c_str(), static_cast<int>(comparison.profileName.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(guard.stmt, 4, comparison.adapterDescription.c_str(), static_cast<int>(comparison.adapterDescription.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(guard.stmt, 5, comparison.architecture.uma ? 1 : 0);
    sqlite3_bind_int(guard.stmt, 6, comparison.architecture.cacheCoherentUma ? 1 : 0);
    sqlite3_bind_int64(guard.stmt, 7, static_cast<sqlite3_int64>(comparison.bufferBytesPerIteration));
    sqlite3_bind_int64(guard.stmt, 8, static_cast<sqlite3_int64>(comparison.optimized.sampleCount));
    sqlite3_bind_double(guard.stmt, 9, comparison.baseline.avgMs);
    sqlite3_bind_double(guard.stmt, 10, comparison.optimized.avgMs);
    sqlite3_bind_double(guard.stmt, 11, comparison.baseline.p99Ms);
    sqlite3_bind_double(guard.stmt, 12, comparison.optimized.p99Ms);
    sqlite3_bind_double(guard.stmt, 13, comparison.avgLatencyDeltaPercent);
    sqlite3_bind_int(guard.stmt, 14, comparison.regressionDetected ? 1 : 0);
    sqlite3_bind_text(guard.stmt, 15, comparison.verdict.c_str(), static_cast<int>(comparison.verdict.size()), SQLITE_TRANSIENT);

    if (sqlite3_step(guard.stmt) != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        return false;
    }

    return EnforceRetentionBound(outError);
}

bool SqliteBenchmarkStore::EnforceRetentionBound(std::string& outError) {
    auto* db = static_cast<sqlite3*>(dbHandle_);
    const char* kDeleteOldSql = R"sql(
        DELETE FROM benchmark_runs
        WHERE id NOT IN (
            SELECT id FROM benchmark_runs ORDER BY id DESC LIMIT ?1
        );
    )sql";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db, kDeleteOldSql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }

    sqlite3_bind_int64(guard.stmt, 1, static_cast<sqlite3_int64>(maxRetainedRuns_));
    if (sqlite3_step(guard.stmt) != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    return true;
}

std::vector<StoredBenchmarkRecord> SqliteBenchmarkStore::ListRecentBenchmarks(
    std::size_t limit,
    std::string& outError) {
    std::vector<StoredBenchmarkRecord> records;
    auto* db = static_cast<sqlite3*>(dbHandle_);
    if (db == nullptr) {
        outError = "Database is not open";
        return records;
    }

    const std::size_t boundedLimit = std::clamp<std::size_t>(limit, 1, maxRetainedRuns_);
    const char* kSelectSql = R"sql(
        SELECT
            id, recorded_at_utc, benchmark_name, profile_name, adapter_description,
            uma, cache_coherent_uma, buffer_bytes, sample_count,
            baseline_avg_ms, optimized_avg_ms, baseline_p99_ms, optimized_p99_ms,
            avg_delta_percent, regression_detected, verdict
        FROM benchmark_runs
        ORDER BY id DESC
        LIMIT ?1;
    )sql";

    StmtGuard guard;
    if (sqlite3_prepare_v2(db, kSelectSql, -1, &guard.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return records;
    }

    sqlite3_bind_int64(guard.stmt, 1, static_cast<sqlite3_int64>(boundedLimit));

    while (true) {
        const int rc = sqlite3_step(guard.stmt);
        if (rc == SQLITE_DONE) {
            break;
        }
        if (rc != SQLITE_ROW) {
            outError = sqlite3_errmsg(db);
            break;
        }

        StoredBenchmarkRecord rec{};
        rec.id = sqlite3_column_int64(guard.stmt, 0);
        rec.recordedAtUtc = ReadColumnText(guard.stmt, 1);
        rec.benchmarkName = ReadColumnText(guard.stmt, 2);
        rec.profileName = ReadColumnText(guard.stmt, 3);
        rec.adapterDescription = ReadColumnText(guard.stmt, 4);
        rec.uma = (sqlite3_column_int(guard.stmt, 5) != 0);
        rec.cacheCoherentUma = (sqlite3_column_int(guard.stmt, 6) != 0);
        rec.bufferBytesPerIteration = static_cast<std::uint64_t>(sqlite3_column_int64(guard.stmt, 7));
        rec.sampleCount = static_cast<std::size_t>(sqlite3_column_int64(guard.stmt, 8));
        rec.baselineAvgMs = sqlite3_column_double(guard.stmt, 9);
        rec.optimizedAvgMs = sqlite3_column_double(guard.stmt, 10);
        rec.baselineP99Ms = sqlite3_column_double(guard.stmt, 11);
        rec.optimizedP99Ms = sqlite3_column_double(guard.stmt, 12);
        rec.avgLatencyDeltaPercent = sqlite3_column_double(guard.stmt, 13);
        rec.regressionDetected = (sqlite3_column_int(guard.stmt, 14) != 0);
        rec.verdict = ReadColumnText(guard.stmt, 15);
        records.push_back(std::move(rec));
    }

    return records;
}

}  // namespace unifierram::optimization
