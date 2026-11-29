#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace unifierram::service {

inline constexpr std::uint32_t kIpcMagic = 0x5552414Du;  // 'URAM'
inline constexpr std::uint16_t kIpcProtocolVersion = 1;
inline constexpr std::size_t kMaxIpcPayloadBytes = 16384;
inline constexpr std::size_t kIpcHeaderBytes = 12;

/// Strict command allowlist accepted by the service IPC server.
enum class IpcCommand : std::uint16_t {
    Ping = 1,
    GetSnapshot = 2,
    GetProfile = 3,
    SetProfile = 4
};

enum class IpcStatus : std::uint16_t {
    Ok = 0,
    InvalidMessage = 1,
    UnsupportedVersion = 2,
    PayloadTooLarge = 3,
    CommandNotAllowed = 4,
    InvalidArgument = 5,
    Unauthorized = 6,
    InternalError = 7
};

struct IpcRequestFrame {
    std::uint16_t protocolVersion{kIpcProtocolVersion};
    std::uint16_t commandRaw{0};
    std::string payload;
};

struct IpcResponseFrame {
    std::uint16_t protocolVersion{kIpcProtocolVersion};
    IpcStatus status{IpcStatus::Ok};
    std::string payload;
};

/// Validates a local named pipe path (`\\.\pipe\<safe_name>`), rejecting UNC/traversal.
[[nodiscard]] bool IsValidLocalPipeName(std::wstring_view pipeName) noexcept;

[[nodiscard]] bool IsAllowedCommand(std::uint16_t commandRaw) noexcept;

/// Serializes an IPC request into header + payload bytes.
[[nodiscard]] bool EncodeRequest(
    const IpcRequestFrame& request,
    std::vector<std::uint8_t>& outBytes,
    std::string& outError);

/// Decodes and strictly validates an IPC request header + payload.
[[nodiscard]] IpcStatus DecodeAndValidateRequest(
    const std::uint8_t* headerBytes,
    std::size_t headerSize,
    std::uint32_t& outPayloadLength,
    IpcRequestFrame& outRequest,
    std::string& outError);

/// Serializes an IPC response into header + payload bytes.
[[nodiscard]] bool EncodeResponse(
    const IpcResponseFrame& response,
    std::vector<std::uint8_t>& outBytes,
    std::string& outError);

/// Decodes and validates an IPC response header.
[[nodiscard]] bool DecodeResponseHeader(
    const std::uint8_t* headerBytes,
    std::size_t headerSize,
    IpcResponseFrame& outResponse,
    std::uint32_t& outPayloadLength,
    std::string& outError);

}  // namespace unifierram::service
