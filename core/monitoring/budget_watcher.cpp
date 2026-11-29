#include "core/monitoring/budget_watcher.hpp"

#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include "core/safety/com_utils.hpp"

namespace unifierram::monitoring {
namespace {

using Microsoft::WRL::ComPtr;

}  // namespace

struct DxgiBudgetWatcher::Registration {
    ComPtr<IDXGIAdapter3> adapter3;
    HANDLE eventHandle{nullptr};
    DWORD cookie{0};

    Registration() = default;
    Registration(const Registration&) = delete;
    Registration& operator=(const Registration&) = delete;

    Registration(Registration&& other) noexcept
        : adapter3(std::move(other.adapter3)),
          eventHandle(other.eventHandle),
          cookie(other.cookie) {
        other.eventHandle = nullptr;
        other.cookie = 0;
    }

    Registration& operator=(Registration&& other) noexcept {
        if (this != &other) {
            Reset();
            adapter3 = std::move(other.adapter3);
            eventHandle = other.eventHandle;
            cookie = other.cookie;
            other.eventHandle = nullptr;
            other.cookie = 0;
        }
        return *this;
    }

    ~Registration() { Reset(); }

    void Reset() noexcept {
        if (adapter3 && cookie != 0) {
            adapter3->UnregisterVideoMemoryBudgetChangeNotification(cookie);
            cookie = 0;
        }
        if (eventHandle != nullptr) {
            CloseHandle(eventHandle);
            eventHandle = nullptr;
        }
        adapter3.Reset();
    }
};

DxgiBudgetWatcher::DxgiBudgetWatcher(NotificationCallback onBudgetChanged)
    : onBudgetChanged_(std::move(onBudgetChanged)) {}

DxgiBudgetWatcher::~DxgiBudgetWatcher() {
    Stop();
}

bool DxgiBudgetWatcher::IsRunning() const noexcept {
    return running_.load(std::memory_order_acquire);
}

std::size_t DxgiBudgetWatcher::RegisteredAdapterCount() const noexcept {
    return registeredCount_.load(std::memory_order_acquire);
}

bool DxgiBudgetWatcher::Start(std::string& outError) {
    std::scoped_lock lock(lifecycleMutex_);
    if (worker_.joinable()) {
        return true;
    }

    ComPtr<IDXGIFactory1> factory;
    const HRESULT factoryHr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(factoryHr) || !factory) {
        outError = "CreateDXGIFactory1 failed (" + safety::FormatHResult(factoryHr) + ")";
        return false;
    }

    HANDLE stopEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (stopEvt == nullptr) {
        outError = "CreateEventW(stop) failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    stopEvent_ = stopEvt;

    registrations_.clear();
    // Reserve index 0 of WaitForMultipleObjects for stopEvent_.
    constexpr UINT kMaxWatchedAdapters = MAXIMUM_WAIT_OBJECTS - 1;
    for (UINT idx = 0; idx < kMaxWatchedAdapters; ++idx) {
        ComPtr<IDXGIAdapter1> adapter1;
        const HRESULT enumHr = factory->EnumAdapters1(idx, &adapter1);
        if (enumHr == DXGI_ERROR_NOT_FOUND || FAILED(enumHr) || !adapter1) {
            break;
        }

        ComPtr<IDXGIAdapter3> adapter3;
        if (FAILED(adapter1.As(&adapter3)) || !adapter3) {
            continue;
        }

        HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (evt == nullptr) {
            continue;
        }

        DWORD cookie = 0;
        const HRESULT regHr = adapter3->RegisterVideoMemoryBudgetChangeNotificationEvent(evt, &cookie);
        if (FAILED(regHr) || cookie == 0) {
            CloseHandle(evt);
            continue;
        }

        Registration reg{};
        reg.adapter3 = std::move(adapter3);
        reg.eventHandle = evt;
        reg.cookie = cookie;
        registrations_.push_back(std::move(reg));
    }

    registeredCount_.store(registrations_.size(), std::memory_order_release);
    running_.store(true, std::memory_order_release);
    worker_ = std::jthread([this, stopEvt](std::stop_token token) { WatchLoop(token, stopEvt); });
    return true;
}

void DxgiBudgetWatcher::Stop() {
    std::jthread localWorker;
    HANDLE localStopEvent = nullptr;
    {
        std::scoped_lock lock(lifecycleMutex_);
        if (stopEvent_ != nullptr) {
            SetEvent(static_cast<HANDLE>(stopEvent_));
            localStopEvent = static_cast<HANDLE>(stopEvent_);
            stopEvent_ = nullptr;
        }
        if (worker_.joinable()) {
            worker_.request_stop();
            localWorker = std::move(worker_);
        }
    }

    if (localWorker.joinable()) {
        localWorker.join();
    }

    {
        std::scoped_lock lock(lifecycleMutex_);
        registrations_.clear();
        registeredCount_.store(0, std::memory_order_release);
    }

    if (localStopEvent != nullptr) {
        CloseHandle(localStopEvent);
    }
    running_.store(false, std::memory_order_release);
}

void DxgiBudgetWatcher::WatchLoop(std::stop_token stopToken, void* stopEvtPtr) {
    std::vector<HANDLE> handles;
    handles.push_back(static_cast<HANDLE>(stopEvtPtr));
    {
        std::scoped_lock lock(lifecycleMutex_);
        for (const auto& reg : registrations_) {
            handles.push_back(reg.eventHandle);
        }
    }

    while (!stopToken.stop_requested()) {
        const DWORD res = WaitForMultipleObjects(
            static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
        if (res == WAIT_OBJECT_0 || res == WAIT_FAILED) {
            break;
        }
        if (res > WAIT_OBJECT_0 && res < WAIT_OBJECT_0 + handles.size()) {
            if (onBudgetChanged_) {
                onBudgetChanged_();
            }
        }
    }

    running_.store(false, std::memory_order_release);
}

}  // namespace unifierram::monitoring
