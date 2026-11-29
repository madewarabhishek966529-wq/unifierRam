#include "apps/service/named_pipe_ipc.hpp"

#include <windows.h>
#include <sddl.h>

#include <array>
#include <vector>

namespace unifierram::service {
namespace {

class UniqueHandle {
public:
    UniqueHandle() noexcept = default;
    explicit UniqueHandle(HANDLE handle) noexcept
        : handle_(handle == INVALID_HANDLE_VALUE ? nullptr : handle) {}
    ~UniqueHandle() { Reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : handle_(other.handle_) {
        other.handle_ = nullptr;
    }

    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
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
    [[nodiscard]] HANDLE Release() noexcept {
        HANDLE h = handle_;
        handle_ = nullptr;
        return h;
    }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

private:
    HANDLE handle_{nullptr};
};

struct LocalFreeGuard {
    void* ptr{nullptr};
    ~LocalFreeGuard() {
        if (ptr != nullptr) {
            LocalFree(ptr);
        }
    }
};

[[nodiscard]] bool QueryTokenUserSidBytes(HANDLE token, std::vector<std::uint8_t>& outSid) {
    DWORD requiredBytes = 0;
    (void)GetTokenInformation(token, TokenUser, nullptr, 0, &requiredBytes);
    if (requiredBytes == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }

    std::vector<std::uint8_t> buffer(requiredBytes);
    if (!GetTokenInformation(token, TokenUser, buffer.data(), requiredBytes, &requiredBytes)) {
        return false;
    }

    const auto* userInfo = reinterpret_cast<const TOKEN_USER*>(buffer.data());
    if (userInfo->User.Sid == nullptr || !IsValidSid(userInfo->User.Sid)) {
        return false;
    }

    const DWORD sidLen = GetLengthSid(userInfo->User.Sid);
    outSid.resize(sidLen);
    return CopySid(sidLen, outSid.data(), userInfo->User.Sid) != FALSE;
}

[[nodiscard]] bool QueryCurrentProcessUserSidBytes(
    std::vector<std::uint8_t>& outSid,
    std::string& outError) {
    HANDLE rawToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &rawToken)) {
        outError = "OpenProcessToken failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    UniqueHandle token(rawToken);
    if (!QueryTokenUserSidBytes(token.Get(), outSid)) {
        outError = "GetTokenInformation(TokenUser) failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    return true;
}

[[nodiscard]] bool AuthenticateConnectedClient(HANDLE pipeHandle, std::string& outError) {
    std::vector<std::uint8_t> expectedSid;
    if (!QueryCurrentProcessUserSidBytes(expectedSid, outError)) {
        return false;
    }

    if (!ImpersonateNamedPipeClient(pipeHandle)) {
        outError = "ImpersonateNamedPipeClient failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    HANDLE rawClientToken = nullptr;
    const BOOL openOk = OpenThreadToken(
        GetCurrentThread(), TOKEN_QUERY, TRUE, &rawClientToken);
    const DWORD openErr = GetLastError();
    (void)RevertToSelf();

    if (!openOk || rawClientToken == nullptr) {
        outError = "OpenThreadToken failed (" + std::to_string(openErr) + ")";
        return false;
    }

    UniqueHandle clientToken(rawClientToken);
    std::vector<std::uint8_t> clientSid;
    if (!QueryTokenUserSidBytes(clientToken.Get(), clientSid)) {
        outError = "Client GetTokenInformation(TokenUser) failed";
        return false;
    }

    if (!EqualSid(clientSid.data(), expectedSid.data())) {
        outError = "Client user SID does not match authorized server owner";
        return false;
    }

    return true;
}

[[nodiscard]] bool TransferPipeOverlapped(
    HANDLE pipeHandle,
    void* buffer,
    std::size_t byteCount,
    bool isWrite) {
    auto* bytePtr = static_cast<std::uint8_t*>(buffer);
    std::size_t offset = 0;

    while (offset < byteCount) {
        UniqueHandle evt(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!evt) {
            return false;
        }
        OVERLAPPED ov{};
        ov.hEvent = evt.Get();

        DWORD transferred = 0;
        const DWORD chunk = static_cast<DWORD>(byteCount - offset);
        const BOOL ok = isWrite
                            ? WriteFile(pipeHandle, bytePtr + offset, chunk, &transferred, &ov)
                            : ReadFile(pipeHandle, bytePtr + offset, chunk, &transferred, &ov);
        if (!ok) {
            if (GetLastError() != ERROR_IO_PENDING) {
                return false;
            }
            const DWORD waitRes = WaitForSingleObject(evt.Get(), 5000);
            if (waitRes != WAIT_OBJECT_0 ||
                !GetOverlappedResult(pipeHandle, &ov, &transferred, FALSE)) {
                CancelIoEx(pipeHandle, &ov);
                return false;
            }
        }
        if (transferred == 0) {
            return false;
        }
        offset += transferred;
    }
    return true;
}

[[nodiscard]] bool TransferPipeSync(
    HANDLE pipeHandle,
    void* buffer,
    std::size_t byteCount,
    bool isWrite) {
    auto* bytePtr = static_cast<std::uint8_t*>(buffer);
    std::size_t offset = 0;

    while (offset < byteCount) {
        DWORD transferred = 0;
        const DWORD chunk = static_cast<DWORD>(byteCount - offset);
        const BOOL ok = isWrite
                            ? WriteFile(pipeHandle, bytePtr + offset, chunk, &transferred, nullptr)
                            : ReadFile(pipeHandle, bytePtr + offset, chunk, &transferred, nullptr);
        if (!ok || transferred == 0) {
            return false;
        }
        offset += transferred;
    }
    return true;
}

[[nodiscard]] HANDLE CreateSecuredPipeInstance(
    const std::wstring& pipeName,
    const std::wstring& sddl,
    bool firstInstance,
    std::string& outError) {
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) {
        outError = "ConvertStringSecurityDescriptorToSecurityDescriptorW failed (" +
                   std::to_string(GetLastError()) + ")";
        return INVALID_HANDLE_VALUE;
    }
    LocalFreeGuard sdGuard{sd};

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    sa.bInheritHandle = FALSE;

    DWORD openMode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED;
    if (firstInstance) {
        openMode |= FILE_FLAG_FIRST_PIPE_INSTANCE;
    }

    const DWORD pipeMode =
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS;

    HANDLE pipe = CreateNamedPipeW(
        pipeName.c_str(),
        openMode,
        pipeMode,
        PIPE_UNLIMITED_INSTANCES,
        static_cast<DWORD>(kIpcHeaderBytes + kMaxIpcPayloadBytes),
        static_cast<DWORD>(kIpcHeaderBytes + kMaxIpcPayloadBytes),
        1000,
        &sa);
    if (pipe == INVALID_HANDLE_VALUE) {
        outError = "CreateNamedPipeW failed (" + std::to_string(GetLastError()) + ")";
    }
    return pipe;
}

}  // namespace

bool BuildRestrictivePipeSddlForCurrentUser(
    std::wstring& outSddl,
    std::string& outError) {
    HANDLE rawToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &rawToken)) {
        outError = "OpenProcessToken failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    UniqueHandle token(rawToken);

    std::vector<std::uint8_t> userSid;
    if (!QueryTokenUserSidBytes(token.Get(), userSid)) {
        outError = "GetTokenInformation(TokenUser) failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    LPWSTR userSidStr = nullptr;
    if (!ConvertSidToStringSidW(userSid.data(), &userSidStr) || userSidStr == nullptr) {
        outError = "ConvertSidToStringSidW(User) failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    LocalFreeGuard userSidGuard{userSidStr};

    // If running inside an AppContainer, Windows requires the process's own AppContainer SID
    // in the DACL alongside the user SID (never All Application Packages / Everyone).
    std::wstring appContainerClause;
    DWORD isAppContainer = 0;
    DWORD acSize = sizeof(isAppContainer);
    if (GetTokenInformation(token.Get(), TokenIsAppContainer, &isAppContainer, acSize, &acSize) &&
        isAppContainer != 0) {
        DWORD acSidBytes = 0;
        (void)GetTokenInformation(token.Get(), TokenAppContainerSid, nullptr, 0, &acSidBytes);
        if (acSidBytes > 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            std::vector<std::uint8_t> acBuffer(acSidBytes);
            if (GetTokenInformation(
                    token.Get(), TokenAppContainerSid, acBuffer.data(), acSidBytes, &acSidBytes)) {
                const auto* acInfo =
                    reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(acBuffer.data());
                LPWSTR acSidStr = nullptr;
                if (acInfo->TokenAppContainer != nullptr &&
                    ConvertSidToStringSidW(acInfo->TokenAppContainer, &acSidStr) &&
                    acSidStr != nullptr) {
                    LocalFreeGuard acSidGuard{acSidStr};
                    appContainerClause = std::wstring(L"(A;;GA;;;") + acSidStr + L")";
                }
            }
        }
    }

    // Match the server process's own Mandatory Integrity Level so No-Write-Up (NW)
    // protects against lower-IL processes while remaining usable at the server's IL.
    std::wstring integrityClause;
    DWORD ilBytes = 0;
    (void)GetTokenInformation(token.Get(), TokenIntegrityLevel, nullptr, 0, &ilBytes);
    if (ilBytes > 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<std::uint8_t> ilBuffer(ilBytes);
        if (GetTokenInformation(token.Get(), TokenIntegrityLevel, ilBuffer.data(), ilBytes, &ilBytes)) {
            const auto* tml = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(ilBuffer.data());
            LPWSTR ilSidStr = nullptr;
            if (tml->Label.Sid != nullptr &&
                ConvertSidToStringSidW(tml->Label.Sid, &ilSidStr) &&
                ilSidStr != nullptr) {
                LocalFreeGuard ilSidGuard{ilSidStr};
                integrityClause = std::wstring(L"S:(ML;;NW;;;") + ilSidStr + L")";
            }
        }
    }

    // Protected DACL: grant access strictly to current user SID, LocalSystem (SY),
    // and the current AppContainer SID when applicable.
    outSddl = std::wstring(L"D:P(A;;GA;;;") + userSidStr + L")(A;;GA;;;SY)" +
              appContainerClause + integrityClause;
    return true;
}

NamedPipeIpcServer::NamedPipeIpcServer(std::wstring pipeName, RequestHandler handler)
    : pipeName_(std::move(pipeName)), handler_(std::move(handler)) {}

NamedPipeIpcServer::~NamedPipeIpcServer() {
    Stop();
}

const std::wstring& NamedPipeIpcServer::PipeName() const noexcept {
    return pipeName_;
}

bool NamedPipeIpcServer::IsRunning() const noexcept {
    return running_.load(std::memory_order_acquire);
}

bool NamedPipeIpcServer::Start(std::string& outError) {
    std::scoped_lock lock(lifecycleMutex_);
    if (worker_.joinable()) {
        return true;
    }
    if (!IsValidLocalPipeName(pipeName_)) {
        outError = "Invalid local named pipe path";
        return false;
    }
    if (!handler_) {
        outError = "IPC request handler must not be empty";
        return false;
    }

    std::wstring sddl;
    if (!BuildRestrictivePipeSddlForCurrentUser(sddl, outError)) {
        return false;
    }

    HANDLE evt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (evt == nullptr) {
        outError = "CreateEventW failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    stopEvent_ = evt;

    UniqueHandle initialPipe(CreateSecuredPipeInstance(pipeName_, sddl, true, outError));
    if (!initialPipe) {
        CloseHandle(evt);
        stopEvent_ = nullptr;
        return false;
    }

    running_.store(true, std::memory_order_release);
    HANDLE rawInitial = initialPipe.Release();
    UniqueHandle readyEvt(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    HANDLE readyHandle = readyEvt.Get();
    worker_ = std::jthread(
        [this, rawInitial, readyHandle](std::stop_token token) mutable {
            if (readyHandle != nullptr) {
                SetEvent(readyHandle);
            }
            ServeLoop(token, rawInitial, L"");
        });

    if (readyEvt) {
        (void)WaitForSingleObject(readyEvt.Get(), 2000);
    }

    return true;
}

void NamedPipeIpcServer::Stop() {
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
    if (localStopEvent != nullptr) {
        CloseHandle(localStopEvent);
    }
    running_.store(false, std::memory_order_release);
}

void NamedPipeIpcServer::ServeLoop(
    std::stop_token stopToken,
    void* precreatedPipe,
    std::wstring /*sddl*/) {
    UniqueHandle pipeGuard(static_cast<HANDLE>(precreatedPipe));
    if (!pipeGuard) {
        running_.store(false, std::memory_order_release);
        return;
    }

    while (!stopToken.stop_requested()) {
        UniqueHandle connectEvt(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!connectEvt) {
            break;
        }

        OVERLAPPED ov{};
        ov.hEvent = connectEvt.Get();

        BOOL connected = ConnectNamedPipe(pipeGuard.Get(), &ov);
        if (!connected) {
            const DWORD err = GetLastError();
            if (err == ERROR_PIPE_CONNECTED) {
                connected = TRUE;
            } else if (err == ERROR_IO_PENDING) {
                HANDLE waitHandles[2] = {connectEvt.Get(), static_cast<HANDLE>(stopEvent_)};
                const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
                if (waitRes == WAIT_OBJECT_0) {
                    DWORD transferred = 0;
                    connected = GetOverlappedResult(pipeGuard.Get(), &ov, &transferred, FALSE);
                } else {
                    CancelIoEx(pipeGuard.Get(), &ov);
                    break;
                }
            } else {
                break;
            }
        }

        if (connected) {
            HandleClientPipe(pipeGuard.Get());
            FlushFileBuffers(pipeGuard.Get());
            DisconnectNamedPipe(pipeGuard.Get());
        }
    }

    running_.store(false, std::memory_order_release);
}

void NamedPipeIpcServer::HandleClientPipe(void* pipeHandlePtr) {
    HANDLE pipeHandle = static_cast<HANDLE>(pipeHandlePtr);

    auto sendResponse = [&](const IpcResponseFrame& resp) {
        std::vector<std::uint8_t> bytes;
        std::string encodeErr;
        if (EncodeResponse(resp, bytes, encodeErr)) {
            (void)TransferPipeOverlapped(pipeHandle, bytes.data(), bytes.size(), true);
        }
    };

    std::string authErr;
    if (!AuthenticateConnectedClient(pipeHandle, authErr)) {
        sendResponse(IpcResponseFrame{kIpcProtocolVersion, IpcStatus::Unauthorized, authErr});
        return;
    }

    std::array<std::uint8_t, kIpcHeaderBytes> header{};
    if (!TransferPipeOverlapped(pipeHandle, header.data(), header.size(), false)) {
        return;
    }

    std::uint32_t payloadLen = 0;
    IpcRequestFrame req{};
    std::string decodeErr;
    const IpcStatus status =
        DecodeAndValidateRequest(header.data(), header.size(), payloadLen, req, decodeErr);
    if (status != IpcStatus::Ok) {
        sendResponse(IpcResponseFrame{kIpcProtocolVersion, status, decodeErr});
        return;
    }

    if (payloadLen > 0) {
        req.payload.resize(payloadLen);
        if (!TransferPipeOverlapped(pipeHandle, req.payload.data(), payloadLen, false)) {
            return;
        }
    }

    const IpcResponseFrame response =
        handler_(static_cast<IpcCommand>(req.commandRaw), req.payload);
    sendResponse(response);
}

NamedPipeIpcClient::NamedPipeIpcClient(std::wstring pipeName)
    : pipeName_(std::move(pipeName)) {}

bool NamedPipeIpcClient::SendRequest(
    IpcCommand command,
    const std::string& payload,
    IpcResponseFrame& outResponse,
    std::string& outError) const {
    IpcRequestFrame req{};
    req.protocolVersion = kIpcProtocolVersion;
    req.commandRaw = static_cast<std::uint16_t>(command);
    req.payload = payload;

    std::vector<std::uint8_t> rawBytes;
    if (!EncodeRequest(req, rawBytes, outError)) {
        return false;
    }
    return SendRawBytes(rawBytes, outResponse, outError);
}

bool NamedPipeIpcClient::SendRawBytes(
    const std::vector<std::uint8_t>& rawFrame,
    IpcResponseFrame& outResponse,
    std::string& outError) const {
    if (!IsValidLocalPipeName(pipeName_)) {
        outError = "Invalid local named pipe path";
        return false;
    }

    UniqueHandle pipe;
    const ULONGLONG deadlineMs = GetTickCount64() + 2000ULL;
    DWORD lastErr = 0;
    while (true) {
        HANDLE raw = CreateFileW(
            pipeName_.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
            nullptr);
        if (raw != INVALID_HANDLE_VALUE) {
            pipe = UniqueHandle(raw);
            break;
        }
        lastErr = GetLastError();
        if (GetTickCount64() >= deadlineMs) {
            outError = "CreateFileW on pipe failed (" + std::to_string(lastErr) + ")";
            return false;
        }
        if (lastErr == ERROR_PIPE_BUSY) {
            (void)WaitNamedPipeW(pipeName_.c_str(), 100);
        } else if (lastErr == ERROR_FILE_NOT_FOUND) {
            Sleep(10);
        } else {
            outError = "CreateFileW on pipe failed (" + std::to_string(lastErr) + ")";
            return false;
        }
    }

    if (!TransferPipeSync(
            pipe.Get(), const_cast<std::uint8_t*>(rawFrame.data()), rawFrame.size(), true)) {
        outError = "Failed to write IPC request (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    std::array<std::uint8_t, kIpcHeaderBytes> header{};
    if (!TransferPipeSync(pipe.Get(), header.data(), header.size(), false)) {
        outError = "Failed to read IPC response header (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    std::uint32_t payloadLen = 0;
    if (!DecodeResponseHeader(header.data(), header.size(), outResponse, payloadLen, outError)) {
        return false;
    }

    if (payloadLen > 0) {
        outResponse.payload.resize(payloadLen);
        if (!TransferPipeSync(pipe.Get(), outResponse.payload.data(), payloadLen, false)) {
            outError = "Failed to read IPC response payload";
            return false;
        }
    }

    return true;
}

}  // namespace unifierram::service
