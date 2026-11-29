#pragma once

#include "apps/service/ipc_protocol.hpp"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace unifierram::service {

/// Builds a restrictive Windows SDDL string allowing access only to the current
/// authenticated user SID and LocalSystem (`SY`).
[[nodiscard]] bool BuildRestrictivePipeSddlForCurrentUser(
    std::wstring& outSddl,
    std::string& outError);

/// Local named-pipe server secured with an explicit DACL, PIPE_REJECT_REMOTE_CLIENTS,
/// caller SID authentication, message-size bounds, and strict command allowlisting.
class NamedPipeIpcServer {
public:
    using RequestHandler = std::function<IpcResponseFrame(IpcCommand, const std::string&)>;

    NamedPipeIpcServer(std::wstring pipeName, RequestHandler handler);
    ~NamedPipeIpcServer();

    NamedPipeIpcServer(const NamedPipeIpcServer&) = delete;
    NamedPipeIpcServer& operator=(const NamedPipeIpcServer&) = delete;

    [[nodiscard]] bool Start(std::string& outError);
    void Stop();

    [[nodiscard]] bool IsRunning() const noexcept;
    [[nodiscard]] const std::wstring& PipeName() const noexcept;

private:
    void ServeLoop(std::stop_token stopToken, void* precreatedPipe, std::wstring sddl);
    void HandleClientPipe(void* pipeHandle);

    std::wstring pipeName_;
    RequestHandler handler_;
    std::mutex lifecycleMutex_;
    std::jthread worker_;
    void* stopEvent_{nullptr};
    std::atomic<bool> running_{false};
};

/// Authenticated local named-pipe client matching the versioned bounded protocol.
class NamedPipeIpcClient {
public:
    explicit NamedPipeIpcClient(std::wstring pipeName);

    [[nodiscard]] bool SendRequest(
        IpcCommand command,
        const std::string& payload,
        IpcResponseFrame& outResponse,
        std::string& outError) const;

    [[nodiscard]] bool SendRawBytes(
        const std::vector<std::uint8_t>& rawFrame,
        IpcResponseFrame& outResponse,
        std::string& outError) const;

private:
    std::wstring pipeName_;
};

}  // namespace unifierram::service
