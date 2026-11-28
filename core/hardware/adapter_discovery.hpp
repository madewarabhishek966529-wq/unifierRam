#pragma once

#include "core/hardware/hardware_types.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace unifierram::hardware {

/// Abstraction for querying host physical RAM, DXGI adapters, and D3D12 architecture.
/// Enables deterministic unit tests with fake probes alongside the live Windows implementation.
class IHardwareProbe {
public:
    virtual ~IHardwareProbe() = default;

    [[nodiscard]] virtual bool QuerySystemMemory(SystemMemorySnapshot& outSystem) const = 0;

    [[nodiscard]] virtual bool EnumerateAdapters(
        bool queryD3d12Architecture,
        std::vector<AdapterStaticInfo>& outAdapters,
        std::vector<std::string>& outWarnings) const = 0;

    [[nodiscard]] virtual bool CaptureMemorySamples(
        bool queryD3d12Architecture,
        std::vector<AdapterMemorySample>& outSamples,
        std::vector<std::string>& outWarnings) const = 0;
};

/// Live DXGI + D3D12 hardware probe using RAII COM handles and read-only queries.
class DxgiD3d12HardwareProbe final : public IHardwareProbe {
public:
    DxgiD3d12HardwareProbe() = default;

    [[nodiscard]] bool QuerySystemMemory(SystemMemorySnapshot& outSystem) const override;

    [[nodiscard]] bool EnumerateAdapters(
        bool queryD3d12Architecture,
        std::vector<AdapterStaticInfo>& outAdapters,
        std::vector<std::string>& outWarnings) const override;

    [[nodiscard]] bool CaptureMemorySamples(
        bool queryD3d12Architecture,
        std::vector<AdapterMemorySample>& outSamples,
        std::vector<std::string>& outWarnings) const override;

private:
    struct CachedArchitectureEntry {
        AdapterLuid luid{};
        D3d12ArchitectureInfo info{};
    };

    [[nodiscard]] D3d12ArchitectureInfo GetOrQueryArchitecture(
        const AdapterLuid& luid,
        void* adapter1Ptr) const;

    mutable std::mutex cacheMutex_;
    mutable std::vector<CachedArchitectureEntry> architectureCache_;
};

}  // namespace unifierram::hardware
