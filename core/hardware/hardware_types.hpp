#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace unifierram::hardware {

enum class AdapterKind {
    Hardware,
    Software,
    Remote,
    Unknown
};

enum class ArchitectureTopology {
    Unknown,
    IntegratedUmaCacheCoherent,
    IntegratedUmaNonCoherent,
    DiscreteOrNonUma
};

/// D3D12 architecture feature query results.
/// UMA and CacheCoherentUMA are populated strictly from D3D12 feature queries,
/// never inferred from vendor ID, adapter description, or SharedSystemMemory.
struct D3d12ArchitectureInfo {
    bool supported{false};
    std::int32_t queryHresult{0};
    std::uint32_t nodeIndex{0};
    bool uma{false};
    bool cacheCoherentUma{false};
    bool tileBasedRenderer{false};
    bool isolatedMmu{false};
    bool usedArchitecture1Query{false};

    [[nodiscard]] ArchitectureTopology Classify() const noexcept {
        if (!supported) {
            return ArchitectureTopology::Unknown;
        }
        if (uma && cacheCoherentUma) {
            return ArchitectureTopology::IntegratedUmaCacheCoherent;
        }
        if (uma) {
            return ArchitectureTopology::IntegratedUmaNonCoherent;
        }
        return ArchitectureTopology::DiscreteOrNonUma;
    }
};

struct AdapterLuid {
    std::uint32_t lowPart{0};
    std::int32_t highPart{0};

    bool operator==(const AdapterLuid&) const noexcept = default;
};

struct AdapterStaticInfo {
    std::uint32_t adapterIndex{0};
    std::string description;
    std::uint32_t vendorId{0};
    std::uint32_t deviceId{0};
    std::uint32_t subSysId{0};
    std::uint32_t revision{0};
    AdapterLuid luid{};
    AdapterKind kind{AdapterKind::Unknown};
    std::uint64_t dedicatedVideoMemoryBytes{0};
    std::uint64_t dedicatedSystemMemoryBytes{0};
    std::uint64_t sharedSystemMemoryBytes{0};
    D3d12ArchitectureInfo d3d12Architecture{};
};

/// Current-process DXGI video memory budget info for a single segment group.
struct SegmentBudgetInfo {
    bool supported{false};
    std::int32_t hresult{0};
    std::uint64_t budgetBytes{0};
    std::uint64_t currentUsageBytes{0};
    std::uint64_t availableForReservationBytes{0};
    std::uint64_t currentReservationBytes{0};

    /// Returns usage / budget when the query succeeded and budget > 0; otherwise nullopt.
    [[nodiscard]] std::optional<double> UsageRatio() const noexcept {
        if (!supported || budgetBytes == 0) {
            return std::nullopt;
        }
        return static_cast<double>(currentUsageBytes) / static_cast<double>(budgetBytes);
    }
};

struct AdapterMemorySample {
    std::uint32_t adapterIndex{0};
    AdapterLuid luid{};
    std::string description;
    AdapterKind kind{AdapterKind::Unknown};
    std::uint64_t dedicatedVideoMemoryBytes{0};
    std::uint64_t dedicatedSystemMemoryBytes{0};
    std::uint64_t sharedSystemMemoryBytes{0};
    D3d12ArchitectureInfo d3d12Architecture{};
    SegmentBudgetInfo localSegment{};
    SegmentBudgetInfo nonLocalSegment{};
};

struct SystemMemorySnapshot {
    bool valid{false};
    std::uint32_t win32Error{0};
    std::uint32_t memoryLoadPercent{0};
    std::uint64_t totalPhysicalBytes{0};
    std::uint64_t availablePhysicalBytes{0};
    std::uint64_t totalPageFileBytes{0};
    std::uint64_t availablePageFileBytes{0};
    bool performanceInfoValid{false};
    std::uint64_t systemCacheBytes{0};
    std::uint64_t kernelPagedBytes{0};
    std::uint64_t kernelNonPagedBytes{0};
    std::uint32_t processCount{0};
    std::uint32_t threadCount{0};
    std::uint32_t handleCount{0};

    [[nodiscard]] std::optional<double> AvailablePhysicalRatio() const noexcept {
        if (!valid || totalPhysicalBytes == 0) {
            return std::nullopt;
        }
        return static_cast<double>(availablePhysicalBytes) /
               static_cast<double>(totalPhysicalBytes);
    }

    [[nodiscard]] std::optional<double> AvailableCommitRatio() const noexcept {
        if (!valid || totalPageFileBytes == 0) {
            return std::nullopt;
        }
        return static_cast<double>(availablePageFileBytes) /
               static_cast<double>(totalPageFileBytes);
    }
};

[[nodiscard]] inline const char* ToString(AdapterKind kind) noexcept {
    switch (kind) {
        case AdapterKind::Hardware:
            return "Hardware";
        case AdapterKind::Software:
            return "Software";
        case AdapterKind::Remote:
            return "Remote";
        case AdapterKind::Unknown:
        default:
            return "Unknown";
    }
}

[[nodiscard]] inline const char* ToString(ArchitectureTopology topology) noexcept {
    switch (topology) {
        case ArchitectureTopology::IntegratedUmaCacheCoherent:
            return "Integrated UMA (Cache-Coherent)";
        case ArchitectureTopology::IntegratedUmaNonCoherent:
            return "Integrated UMA (Non-Coherent)";
        case ArchitectureTopology::DiscreteOrNonUma:
            return "Discrete / Non-UMA";
        case ArchitectureTopology::Unknown:
        default:
            return "Unknown";
    }
}

}  // namespace unifierram::hardware
