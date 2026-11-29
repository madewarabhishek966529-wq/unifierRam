#include "core/graphics/d3d12_experiment.hpp"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include "core/safety/com_utils.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

namespace unifierram::graphics {
namespace {

using Microsoft::WRL::ComPtr;

class UniqueEventHandle {
public:
    UniqueEventHandle() noexcept = default;
    explicit UniqueEventHandle(HANDLE handle) noexcept : handle_(handle) {}
    ~UniqueEventHandle() { Reset(); }

    UniqueEventHandle(const UniqueEventHandle&) = delete;
    UniqueEventHandle& operator=(const UniqueEventHandle&) = delete;

    UniqueEventHandle(UniqueEventHandle&& other) noexcept : handle_(other.handle_) {
        other.handle_ = nullptr;
    }

    UniqueEventHandle& operator=(UniqueEventHandle&& other) noexcept {
        if (this != &other) {
            Reset();
            handle_ = other.handle_;
            other.handle_ = nullptr;
        }
        return *this;
    }

    void Reset() noexcept {
        if (handle_ != nullptr) {
            CloseHandle(handle_);
            handle_ = nullptr;
        }
    }

    [[nodiscard]] HANDLE Get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

private:
    HANDLE handle_{nullptr};
};

[[nodiscard]] std::uint64_t AlignUp(std::uint64_t value, std::uint64_t alignment) noexcept {
    if (alignment == 0) {
        return value;
    }
    return ((value + alignment - 1) / alignment) * alignment;
}

[[nodiscard]] D3D12_RESOURCE_DESC MakeBufferDesc(std::uint64_t widthBytes) noexcept {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Alignment = 0;
    desc.Width = widthBytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_NONE;
    return desc;
}

[[nodiscard]] D3D12_HEAP_PROPERTIES MakeHeapProperties(D3D12_HEAP_TYPE type) noexcept {
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    props.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
    props.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
    props.CreationNodeMask = 1;
    props.VisibleNodeMask = 1;
    return props;
}

struct D3d12DeviceContext {
    ComPtr<IDXGIAdapter3> adapter3;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> cmdList;
    ComPtr<ID3D12Fence> fence;
    UniqueEventHandle fenceEvent;
    std::uint64_t nextFenceValue{1};

    [[nodiscard]] bool WaitForGpu(
        std::chrono::milliseconds timeout,
        std::string& outError) {
        const std::uint64_t fenceToWait = nextFenceValue++;
        const HRESULT signalHr = queue->Signal(fence.Get(), fenceToWait);
        if (FAILED(signalHr)) {
            outError = "ID3D12CommandQueue::Signal failed (" + safety::FormatHResult(signalHr) + ")";
            return false;
        }

        if (fence->GetCompletedValue() < fenceToWait) {
            const HRESULT eventHr = fence->SetEventOnCompletion(fenceToWait, fenceEvent.Get());
            if (FAILED(eventHr)) {
                outError =
                    "ID3D12Fence::SetEventOnCompletion failed (" + safety::FormatHResult(eventHr) + ")";
                return false;
            }
            const DWORD timeoutMs = static_cast<DWORD>(std::max<std::int64_t>(1, timeout.count()));
            const DWORD waitRes = WaitForSingleObject(fenceEvent.Get(), timeoutMs);
            if (waitRes != WAIT_OBJECT_0) {
                outError = (waitRes == WAIT_TIMEOUT)
                               ? "GPU fence wait timed out"
                               : ("WaitForSingleObject failed (" + std::to_string(GetLastError()) + ")");
                return false;
            }
        }
        return true;
    }

    ~D3d12DeviceContext() {
        if (queue && fence && fenceEvent) {
            std::string ignored;
            (void)WaitForGpu(std::chrono::seconds(2), ignored);
        }
    }
};

[[nodiscard]] bool InitializeContextForAdapterIndex(
    std::uint32_t adapterIndex,
    D3d12DeviceContext& ctx,
    std::string& outError) {
    ComPtr<IDXGIFactory1> factory;
    HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        outError = "CreateDXGIFactory1 failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    ComPtr<IDXGIAdapter1> adapter1;
    hr = factory->EnumAdapters1(adapterIndex, &adapter1);
    if (FAILED(hr) || !adapter1) {
        outError = "Adapter index " + std::to_string(adapterIndex) +
                   " unavailable (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    (void)adapter1.As(&ctx.adapter3);

    hr = D3D12CreateDevice(adapter1.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&ctx.device));
    if (FAILED(hr) || !ctx.device) {
        outError = "D3D12CreateDevice failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    hr = ctx.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&ctx.queue));
    if (FAILED(hr)) {
        outError = "CreateCommandQueue failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    hr = ctx.device->CreateCommandAllocator(
        D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&ctx.allocator));
    if (FAILED(hr)) {
        outError = "CreateCommandAllocator failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    hr = ctx.device->CreateCommandList(
        0, D3D12_COMMAND_LIST_TYPE_DIRECT, ctx.allocator.Get(), nullptr, IID_PPV_ARGS(&ctx.cmdList));
    if (FAILED(hr)) {
        outError = "CreateCommandList failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }
    hr = ctx.cmdList->Close();
    if (FAILED(hr)) {
        outError = "Initial CommandList::Close failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    hr = ctx.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&ctx.fence));
    if (FAILED(hr)) {
        outError = "CreateFence failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (evt == nullptr) {
        outError = "CreateEventW failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    ctx.fenceEvent = UniqueEventHandle(evt);
    return true;
}

[[nodiscard]] bool StampUploadBuffer(ID3D12Resource* uploadBuf, std::uint64_t bytes, std::uint32_t tag) {
    if (uploadBuf == nullptr || bytes < sizeof(std::uint32_t)) {
        return false;
    }
    void* mapped = nullptr;
    const D3D12_RANGE readRange{0, 0};
    const HRESULT hr = uploadBuf->Map(0, &readRange, &mapped);
    if (FAILED(hr) || mapped == nullptr) {
        return false;
    }

    auto* bytePtr = static_cast<std::uint8_t*>(mapped);
    // Stamp page headers across the buffer so OS/driver pages are deterministically initialized.
    for (std::uint64_t offset = 0; offset < bytes; offset += 4096ULL) {
        const std::uint32_t value = tag ^ static_cast<std::uint32_t>(offset >> 12);
        std::memcpy(bytePtr + offset, &value, sizeof(value));
    }

    const D3D12_RANGE writeRange{0, static_cast<SIZE_T>(bytes)};
    uploadBuf->Unmap(0, &writeRange);
    return true;
}

void QueryProcessMemoryUsage(
    IDXGIAdapter3* adapter3,
    std::uint64_t& outLocalBytes,
    std::uint64_t& outNonLocalBytes) noexcept {
    outLocalBytes = 0;
    outNonLocalBytes = 0;
    if (adapter3 == nullptr) {
        return;
    }

    DXGI_QUERY_VIDEO_MEMORY_INFO localInfo{};
    if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &localInfo))) {
        outLocalBytes = localInfo.CurrentUsage;
    }

    DXGI_QUERY_VIDEO_MEMORY_INFO nonLocalInfo{};
    if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocalInfo))) {
        outNonLocalBytes = nonLocalInfo.CurrentUsage;
    }
}

[[nodiscard]] bool RecordCopyAndExecute(
    D3d12DeviceContext& ctx,
    const std::vector<ComPtr<ID3D12Resource>>& uploadBuffers,
    const std::vector<ComPtr<ID3D12Resource>>& defaultBuffers,
    std::uint64_t bufferSizeBytes,
    std::chrono::milliseconds timeout,
    std::string& outError) {
    HRESULT hr = ctx.allocator->Reset();
    if (FAILED(hr)) {
        outError = "CommandAllocator::Reset failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    hr = ctx.cmdList->Reset(ctx.allocator.Get(), nullptr);
    if (FAILED(hr)) {
        outError = "CommandList::Reset failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    for (std::size_t i = 0; i < uploadBuffers.size(); ++i) {
        ctx.cmdList->CopyBufferRegion(
            defaultBuffers[i].Get(), 0, uploadBuffers[i].Get(), 0, bufferSizeBytes);
    }

    hr = ctx.cmdList->Close();
    if (FAILED(hr)) {
        outError = "CommandList::Close failed (" + safety::FormatHResult(hr) + ")";
        return false;
    }

    ID3D12CommandList* lists[] = {ctx.cmdList.Get()};
    ctx.queue->ExecuteCommandLists(1, lists);
    return ctx.WaitForGpu(timeout, outError);
}

[[nodiscard]] bool RunBaselineIterations(
    D3d12DeviceContext& ctx,
    std::uint32_t iterations,
    std::uint32_t workingSetBuffers,
    std::uint64_t alignedBufferSize,
    std::chrono::milliseconds fenceTimeout,
    std::vector<optimization::BenchmarkSample>& outSamples,
    std::string& outError) {
    outSamples.clear();
    outSamples.reserve(iterations);

    const D3D12_RESOURCE_DESC desc = MakeBufferDesc(alignedBufferSize);
    const D3D12_HEAP_PROPERTIES uploadHeap = MakeHeapProperties(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_HEAP_PROPERTIES defaultHeap = MakeHeapProperties(D3D12_HEAP_TYPE_DEFAULT);

    for (std::uint32_t iter = 0; iter < iterations; ++iter) {
        const auto start = std::chrono::steady_clock::now();

        std::vector<ComPtr<ID3D12Resource>> uploadBufs(workingSetBuffers);
        std::vector<ComPtr<ID3D12Resource>> defaultBufs(workingSetBuffers);

        for (std::uint32_t i = 0; i < workingSetBuffers; ++i) {
            HRESULT hr = ctx.device->CreateCommittedResource(
                &uploadHeap,
                D3D12_HEAP_FLAG_NONE,
                &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ,
                nullptr,
                IID_PPV_ARGS(&uploadBufs[i]));
            if (FAILED(hr)) {
                outError = "Baseline CreateCommittedResource(UPLOAD) failed (" +
                           safety::FormatHResult(hr) + ")";
                return false;
            }

            hr = ctx.device->CreateCommittedResource(
                &defaultHeap,
                D3D12_HEAP_FLAG_NONE,
                &desc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,
                IID_PPV_ARGS(&defaultBufs[i]));
            if (FAILED(hr)) {
                outError = "Baseline CreateCommittedResource(DEFAULT) failed (" +
                           safety::FormatHResult(hr) + ")";
                return false;
            }

            if (!StampUploadBuffer(uploadBufs[i].Get(), alignedBufferSize, iter + i + 1)) {
                outError = "Baseline Map/Unmap failed";
                return false;
            }
        }

        if (!RecordCopyAndExecute(
                ctx, uploadBufs, defaultBufs, alignedBufferSize, fenceTimeout, outError)) {
            return false;
        }

        std::uint64_t localUsage = 0;
        std::uint64_t nonLocalUsage = 0;
        QueryProcessMemoryUsage(ctx.adapter3.Get(), localUsage, nonLocalUsage);

        // Explicitly release per-iteration buffers inside the measured iteration window.
        uploadBufs.clear();
        defaultBufs.clear();

        const auto end = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(end - start).count();
        outSamples.push_back(optimization::BenchmarkSample{ms, localUsage, nonLocalUsage});
    }

    return true;
}

[[nodiscard]] bool RunPlacedReuseIterations(
    D3d12DeviceContext& ctx,
    std::uint32_t iterations,
    std::uint32_t workingSetBuffers,
    std::uint64_t alignedBufferSize,
    std::uint64_t placementStride,
    std::chrono::milliseconds fenceTimeout,
    std::vector<optimization::BenchmarkSample>& outSamples,
    std::string& outError) {
    outSamples.clear();
    outSamples.reserve(iterations);

    const std::uint64_t totalHeapBytes = placementStride * workingSetBuffers;
    const D3D12_RESOURCE_DESC desc = MakeBufferDesc(alignedBufferSize);

    auto createBufferHeap = [&](D3D12_HEAP_TYPE type, ComPtr<ID3D12Heap>& outHeap) -> bool {
        D3D12_HEAP_DESC heapDesc{};
        heapDesc.SizeInBytes = totalHeapBytes;
        heapDesc.Properties = MakeHeapProperties(type);
        heapDesc.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        heapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;

        const HRESULT hr = ctx.device->CreateHeap(&heapDesc, IID_PPV_ARGS(&outHeap));
        if (FAILED(hr)) {
            outError = "CreateHeap failed (" + safety::FormatHResult(hr) + ")";
            return false;
        }
        return true;
    };

    ComPtr<ID3D12Heap> uploadHeap;
    ComPtr<ID3D12Heap> defaultHeap;
    if (!createBufferHeap(D3D12_HEAP_TYPE_UPLOAD, uploadHeap) ||
        !createBufferHeap(D3D12_HEAP_TYPE_DEFAULT, defaultHeap)) {
        return false;
    }

    std::vector<ComPtr<ID3D12Resource>> uploadBufs(workingSetBuffers);
    std::vector<ComPtr<ID3D12Resource>> defaultBufs(workingSetBuffers);
    for (std::uint32_t i = 0; i < workingSetBuffers; ++i) {
        const std::uint64_t offset = static_cast<std::uint64_t>(i) * placementStride;
        HRESULT hr = ctx.device->CreatePlacedResource(
            uploadHeap.Get(),
            offset,
            &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&uploadBufs[i]));
        if (FAILED(hr)) {
            outError = "CreatePlacedResource(UPLOAD) failed (" + safety::FormatHResult(hr) + ")";
            return false;
        }

        hr = ctx.device->CreatePlacedResource(
            defaultHeap.Get(),
            offset,
            &desc,
            D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr,
            IID_PPV_ARGS(&defaultBufs[i]));
        if (FAILED(hr)) {
            outError = "CreatePlacedResource(DEFAULT) failed (" + safety::FormatHResult(hr) + ")";
            return false;
        }
    }

    for (std::uint32_t iter = 0; iter < iterations; ++iter) {
        const auto start = std::chrono::steady_clock::now();

        for (std::uint32_t i = 0; i < workingSetBuffers; ++i) {
            if (!StampUploadBuffer(uploadBufs[i].Get(), alignedBufferSize, iter + i + 1)) {
                outError = "Placed reuse Map/Unmap failed";
                return false;
            }
        }

        if (!RecordCopyAndExecute(
                ctx, uploadBufs, defaultBufs, alignedBufferSize, fenceTimeout, outError)) {
            return false;
        }

        std::uint64_t localUsage = 0;
        std::uint64_t nonLocalUsage = 0;
        QueryProcessMemoryUsage(ctx.adapter3.Get(), localUsage, nonLocalUsage);

        const auto end = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(end - start).count();
        outSamples.push_back(optimization::BenchmarkSample{ms, localUsage, nonLocalUsage});
    }

    return true;
}

}  // namespace

ExperimentExecutionResult D3d12ExperimentRunner::Run(
    const ExperimentConfig& config,
    const hardware::IHardwareProbe& hardwareProbe,
    safety::SafetyController& safetyController) const {
    ExperimentExecutionResult result{};

    if (config.iterations == 0 || config.iterations > kMaxIterations) {
        result.fellBackToNoOp = true;
        result.statusMessage = "Iteration count out of bounds [1, 1000]";
        return result;
    }
    if (config.workingSetBuffers == 0 || config.workingSetBuffers > kMaxWorkingSetBuffers) {
        result.fellBackToNoOp = true;
        result.statusMessage = "Working-set buffer count out of bounds [1, 32]";
        return result;
    }
    if (config.bufferSizeBytes < 4096) {
        result.fellBackToNoOp = true;
        result.statusMessage = "Buffer size must be at least 4096 bytes";
        return result;
    }

    hardware::SystemMemorySnapshot sysMem{};
    if (!hardwareProbe.QuerySystemMemory(sysMem) || !sysMem.valid) {
        result.fellBackToNoOp = true;
        result.statusMessage = "System memory query failed; falling back to no-op";
        return result;
    }

    std::vector<hardware::AdapterStaticInfo> adapters;
    std::vector<std::string> warnings;
    if (!hardwareProbe.EnumerateAdapters(true, adapters, warnings)) {
        result.fellBackToNoOp = true;
        result.statusMessage = "DXGI adapter enumeration failed; falling back to no-op";
        return result;
    }
    if (!safety::IsValidAdapterIndex(config.targetAdapterIndex, adapters.size())) {
        result.fellBackToNoOp = true;
        result.statusMessage = "Target adapter index " +
                               std::to_string(config.targetAdapterIndex) + " out of range";
        return result;
    }

    result.adapter = adapters[config.targetAdapterIndex];
    const std::uint64_t alignedSize =
        AlignUp(config.bufferSizeBytes, D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT);

    D3d12DeviceContext ctx{};
    std::string initError;
    if (!InitializeContextForAdapterIndex(config.targetAdapterIndex, ctx, initError)) {
        result.fellBackToNoOp = true;
        result.statusMessage = "D3D12 context setup failed (" + initError + "); safe no-op";
        return result;
    }

    const D3D12_RESOURCE_DESC probeDesc = MakeBufferDesc(alignedSize);
    const D3D12_RESOURCE_ALLOCATION_INFO allocInfo =
        ctx.device->GetResourceAllocationInfo(0, 1, &probeDesc);
    const std::uint64_t placementStride = AlignUp(
        allocInfo.SizeInBytes,
        std::max<std::uint64_t>(allocInfo.Alignment, D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT));

    // Reserve both upload + default working-set heaps under SafetyController ceilings.
    const std::uint64_t totalReservedBytes =
        placementStride * static_cast<std::uint64_t>(config.workingSetBuffers) * 2ULL;

    const auto reserveDecision = safetyController.TryReserve(totalReservedBytes, sysMem);
    if (!reserveDecision.safeToProceed) {
        result.fellBackToNoOp = true;
        result.statusMessage =
            "SafetyController blocked experiment: " + reserveDecision.reason;
        return result;
    }
    safety::ScopedSafetyReservation guard(safetyController, totalReservedBytes);

    const auto timeout = safetyController.Config().fenceWaitTimeout;
    std::vector<optimization::BenchmarkSample> baselineSamples;
    std::vector<optimization::BenchmarkSample> optimizedSamples;
    std::string execError;

    if (!RunBaselineIterations(
            ctx,
            config.iterations,
            config.workingSetBuffers,
            alignedSize,
            timeout,
            baselineSamples,
            execError)) {
        if (safetyController.Config().autoFallbackOnError) {
            safetyController.TriggerFallback(execError);
        }
        result.fellBackToNoOp = true;
        result.statusMessage = "Baseline run rolled back safely: " + execError;
        return result;
    }

    if (!RunPlacedReuseIterations(
            ctx,
            config.iterations,
            config.workingSetBuffers,
            alignedSize,
            placementStride,
            timeout,
            optimizedSamples,
            execError)) {
        if (safetyController.Config().autoFallbackOnError) {
            safetyController.TriggerFallback(execError);
        }
        result.fellBackToNoOp = true;
        result.statusMessage = "Placed-heap reuse run rolled back safely: " + execError;
        return result;
    }

    result.comparison = optimization::BenchmarkLab::Compare(
        "D3D12 Committed Baseline vs Placed-Heap Reuse",
        config.profileName,
        result.adapter,
        alignedSize,
        config.workingSetBuffers,
        baselineSamples,
        optimizedSamples);
    result.success = true;
    result.fellBackToNoOp = false;
    result.statusMessage = result.comparison.verdict;
    return result;
}

}  // namespace unifierram::graphics
