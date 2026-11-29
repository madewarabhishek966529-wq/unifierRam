#include "core/hardware/adapter_discovery.hpp"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#include "core/safety/com_utils.hpp"
#include "core/safety/safety_limits.hpp"

#include <algorithm>
#include <cwchar>

namespace unifierram::hardware {
namespace {

using Microsoft::WRL::ComPtr;

[[nodiscard]] AdapterKind ClassifyAdapterFlags(UINT flags) noexcept {
    if ((flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
        return AdapterKind::Software;
    }
    if ((flags & DXGI_ADAPTER_FLAG_REMOTE) != 0) {
        return AdapterKind::Remote;
    }
    return AdapterKind::Hardware;
}

[[nodiscard]] SegmentBudgetInfo QuerySegmentBudget(
    IDXGIAdapter3* adapter3,
    DXGI_MEMORY_SEGMENT_GROUP segmentGroup) noexcept {
    SegmentBudgetInfo result{};
    if (adapter3 == nullptr) {
        result.supported = false;
        result.hresult = static_cast<std::int32_t>(E_NOINTERFACE);
        return result;
    }

    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    const HRESULT hr = adapter3->QueryVideoMemoryInfo(0, segmentGroup, &info);
    result.hresult = static_cast<std::int32_t>(hr);
    if (FAILED(hr)) {
        result.supported = false;
        return result;
    }

    result.supported = true;
    result.budgetBytes = info.Budget;
    result.currentUsageBytes = info.CurrentUsage;
    result.availableForReservationBytes = info.AvailableForReservation;
    result.currentReservationBytes = info.CurrentReservation;
    return result;
}

[[nodiscard]] D3d12ArchitectureInfo QueryD3d12ArchitectureInternal(IDXGIAdapter1* adapter1) noexcept {
    D3d12ArchitectureInfo info{};
    if (adapter1 == nullptr) {
        info.queryHresult = static_cast<std::int32_t>(E_POINTER);
        return info;
    }

    ComPtr<ID3D12Device> device;
    const HRESULT createHr = D3D12CreateDevice(
        adapter1, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    if (FAILED(createHr) || !device) {
        info.supported = false;
        info.queryHresult = static_cast<std::int32_t>(createHr);
        return info;
    }

    D3D12_FEATURE_DATA_ARCHITECTURE1 arch1{};
    arch1.NodeIndex = 0;
    const HRESULT arch1Hr = device->CheckFeatureSupport(
        D3D12_FEATURE_ARCHITECTURE1, &arch1, sizeof(arch1));
    if (SUCCEEDED(arch1Hr)) {
        info.supported = true;
        info.queryHresult = static_cast<std::int32_t>(arch1Hr);
        info.nodeIndex = arch1.NodeIndex;
        info.uma = (arch1.UMA != FALSE);
        info.cacheCoherentUma = (arch1.CacheCoherentUMA != FALSE);
        info.tileBasedRenderer = (arch1.TileBasedRenderer != FALSE);
        info.isolatedMmu = (arch1.IsolatedMMU != FALSE);
        info.usedArchitecture1Query = true;
        return info;
    }

    D3D12_FEATURE_DATA_ARCHITECTURE arch{};
    arch.NodeIndex = 0;
    const HRESULT archHr = device->CheckFeatureSupport(
        D3D12_FEATURE_ARCHITECTURE, &arch, sizeof(arch));
    info.queryHresult = static_cast<std::int32_t>(archHr);
    if (SUCCEEDED(archHr)) {
        info.supported = true;
        info.nodeIndex = arch.NodeIndex;
        info.uma = (arch.UMA != FALSE);
        info.cacheCoherentUma = (arch.CacheCoherentUMA != FALSE);
        info.tileBasedRenderer = (arch.TileBasedRenderer != FALSE);
        info.isolatedMmu = false;
        info.usedArchitecture1Query = false;
    } else {
        info.supported = false;
    }

    return info;
}

[[nodiscard]] AdapterStaticInfo BuildStaticInfo(
    UINT index,
    const DXGI_ADAPTER_DESC1& desc,
    D3d12ArchitectureInfo archInfo) {
    AdapterStaticInfo entry{};
    entry.adapterIndex = index;
    entry.description = safety::WideToUtf8(
        std::wstring_view(desc.Description, wcsnlen(desc.Description, 128)));
    entry.vendorId = desc.VendorId;
    entry.deviceId = desc.DeviceId;
    entry.subSysId = desc.SubSysId;
    entry.revision = desc.Revision;
    entry.luid = AdapterLuid{desc.AdapterLuid.LowPart, desc.AdapterLuid.HighPart};
    entry.kind = ClassifyAdapterFlags(desc.Flags);
    entry.dedicatedVideoMemoryBytes = desc.DedicatedVideoMemory;
    entry.dedicatedSystemMemoryBytes = desc.DedicatedSystemMemory;
    entry.sharedSystemMemoryBytes = desc.SharedSystemMemory;
    entry.d3d12Architecture = archInfo;
    return entry;
}

template <typename Fn>
[[nodiscard]] bool ForEachDxgiAdapter(
    std::vector<std::string>& outWarnings,
    Fn&& callback) {
    ComPtr<IDXGIFactory1> factory;
    const HRESULT factoryHr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(factoryHr) || !factory) {
        outWarnings.push_back(
            "CreateDXGIFactory1 failed with HRESULT " + safety::FormatHResult(factoryHr));
        return false;
    }

    for (UINT index = 0; index < safety::kMaxAdapters; ++index) {
        ComPtr<IDXGIAdapter1> adapter1;
        const HRESULT enumHr = factory->EnumAdapters1(index, &adapter1);
        if (enumHr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(enumHr) || !adapter1) {
            outWarnings.push_back(
                "EnumAdapters1(" + std::to_string(index) + ") failed with HRESULT " +
                safety::FormatHResult(enumHr));
            break;
        }

        DXGI_ADAPTER_DESC1 desc{};
        const HRESULT descHr = adapter1->GetDesc1(&desc);
        if (FAILED(descHr)) {
            outWarnings.push_back(
                "IDXGIAdapter1::GetDesc1(" + std::to_string(index) + ") failed with HRESULT " +
                safety::FormatHResult(descHr));
            continue;
        }

        callback(index, adapter1.Get(), desc);
    }

    return true;
}

}  // namespace

bool DxgiD3d12HardwareProbe::QuerySystemMemory(SystemMemorySnapshot& outSystem) const {
    outSystem = SystemMemorySnapshot{};

    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        outSystem.valid = false;
        outSystem.win32Error = GetLastError();
        return false;
    }

    outSystem.valid = true;
    outSystem.win32Error = 0;
    outSystem.memoryLoadPercent = status.dwMemoryLoad;
    outSystem.totalPhysicalBytes = status.ullTotalPhys;
    outSystem.availablePhysicalBytes = status.ullAvailPhys;
    outSystem.totalPageFileBytes = status.ullTotalPageFile;
    outSystem.availablePageFileBytes = status.ullAvailPageFile;

    PERFORMANCE_INFORMATION perfInfo{};
    perfInfo.cb = sizeof(perfInfo);
    if (K32GetPerformanceInfo(&perfInfo, sizeof(perfInfo)) != FALSE && perfInfo.PageSize > 0) {
        const std::uint64_t pageBytes = static_cast<std::uint64_t>(perfInfo.PageSize);
        outSystem.performanceInfoValid = true;
        outSystem.systemCacheBytes = static_cast<std::uint64_t>(perfInfo.SystemCache) * pageBytes;
        outSystem.kernelPagedBytes = static_cast<std::uint64_t>(perfInfo.KernelPaged) * pageBytes;
        outSystem.kernelNonPagedBytes =
            static_cast<std::uint64_t>(perfInfo.KernelNonpaged) * pageBytes;
        outSystem.processCount = perfInfo.ProcessCount;
        outSystem.threadCount = perfInfo.ThreadCount;
        outSystem.handleCount = perfInfo.HandleCount;
    }
    return true;
}

D3d12ArchitectureInfo DxgiD3d12HardwareProbe::GetOrQueryArchitecture(
    const AdapterLuid& luid,
    void* adapter1Ptr) const {
    {
        std::scoped_lock lock(cacheMutex_);
        const auto it = std::find_if(
            architectureCache_.begin(),
            architectureCache_.end(),
            [&](const CachedArchitectureEntry& cached) { return cached.luid == luid; });
        if (it != architectureCache_.end()) {
            return it->info;
        }
    }

    const D3d12ArchitectureInfo queried =
        QueryD3d12ArchitectureInternal(static_cast<IDXGIAdapter1*>(adapter1Ptr));

    {
        std::scoped_lock lock(cacheMutex_);
        const auto it = std::find_if(
            architectureCache_.begin(),
            architectureCache_.end(),
            [&](const CachedArchitectureEntry& cached) { return cached.luid == luid; });
        if (it == architectureCache_.end() && architectureCache_.size() < safety::kMaxAdapters) {
            architectureCache_.push_back(CachedArchitectureEntry{luid, queried});
        }
    }

    return queried;
}

bool DxgiD3d12HardwareProbe::EnumerateAdapters(
    bool queryD3d12Architecture,
    std::vector<AdapterStaticInfo>& outAdapters,
    std::vector<std::string>& outWarnings) const {
    outAdapters.clear();

    return ForEachDxgiAdapter(
        outWarnings,
        [&](UINT index, IDXGIAdapter1* adapter1, const DXGI_ADAPTER_DESC1& desc) {
            const AdapterLuid luid{desc.AdapterLuid.LowPart, desc.AdapterLuid.HighPart};
            D3d12ArchitectureInfo archInfo{};
            if (queryD3d12Architecture) {
                archInfo = GetOrQueryArchitecture(luid, adapter1);
            }
            outAdapters.push_back(BuildStaticInfo(index, desc, archInfo));
        });
}

bool DxgiD3d12HardwareProbe::CaptureMemorySamples(
    bool queryD3d12Architecture,
    std::vector<AdapterMemorySample>& outSamples,
    std::vector<std::string>& outWarnings) const {
    outSamples.clear();

    return ForEachDxgiAdapter(
        outWarnings,
        [&](UINT index, IDXGIAdapter1* adapter1, const DXGI_ADAPTER_DESC1& desc) {
            const AdapterLuid luid{desc.AdapterLuid.LowPart, desc.AdapterLuid.HighPart};
            AdapterMemorySample sample{};
            sample.adapterIndex = index;
            sample.luid = luid;
            sample.description = safety::WideToUtf8(
                std::wstring_view(desc.Description, wcsnlen(desc.Description, 128)));
            sample.kind = ClassifyAdapterFlags(desc.Flags);
            sample.dedicatedVideoMemoryBytes = desc.DedicatedVideoMemory;
            sample.dedicatedSystemMemoryBytes = desc.DedicatedSystemMemory;
            sample.sharedSystemMemoryBytes = desc.SharedSystemMemory;

            if (queryD3d12Architecture) {
                sample.d3d12Architecture = GetOrQueryArchitecture(luid, adapter1);
            }

            ComPtr<IDXGIAdapter3> adapter3;
            const HRESULT qiHr = adapter1->QueryInterface(IID_PPV_ARGS(&adapter3));
            if (SUCCEEDED(qiHr) && adapter3) {
                sample.localSegment =
                    QuerySegmentBudget(adapter3.Get(), DXGI_MEMORY_SEGMENT_GROUP_LOCAL);
                sample.nonLocalSegment =
                    QuerySegmentBudget(adapter3.Get(), DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL);
            } else {
                sample.localSegment.supported = false;
                sample.localSegment.hresult = static_cast<std::int32_t>(qiHr);
                sample.nonLocalSegment.supported = false;
                sample.nonLocalSegment.hresult = static_cast<std::int32_t>(qiHr);
            }

            outSamples.push_back(std::move(sample));
        });
}

}  // namespace unifierram::hardware
