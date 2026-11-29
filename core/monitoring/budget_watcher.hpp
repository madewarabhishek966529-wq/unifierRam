#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace unifierram::monitoring {

/// Event-driven DXGI video memory budget notification watcher.
/// Uses IDXGIAdapter3::RegisterVideoMemoryBudgetChangeNotificationEvent and
/// WaitForMultipleObjects with zero busy-waiting.
class DxgiBudgetWatcher {
public:
    using NotificationCallback = std::function<void()>;

    explicit DxgiBudgetWatcher(NotificationCallback onBudgetChanged);
    ~DxgiBudgetWatcher();

    DxgiBudgetWatcher(const DxgiBudgetWatcher&) = delete;
    DxgiBudgetWatcher& operator=(const DxgiBudgetWatcher&) = delete;

    [[nodiscard]] bool Start(std::string& outError);
    void Stop();

    [[nodiscard]] bool IsRunning() const noexcept;
    [[nodiscard]] std::size_t RegisteredAdapterCount() const noexcept;

private:
    struct Registration;
    void WatchLoop(std::stop_token stopToken, void* stopEvtPtr);

    NotificationCallback onBudgetChanged_;
    std::mutex lifecycleMutex_;
    std::vector<Registration> registrations_;
    void* stopEvent_{nullptr};
    std::jthread worker_;
    std::atomic<bool> running_{false};
    std::atomic<std::size_t> registeredCount_{0};
};

}  // namespace unifierram::monitoring
