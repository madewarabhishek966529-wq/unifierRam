#include "apps/service/ipc_protocol.hpp"

#include <cstring>

namespace unifierram::service {
namespace {

void WriteU16Le(std::uint8_t* dst, std::uint16_t value) noexcept {
    dst[0] = static_cast<std::uint8_t>(value & 0xFFu);
    dst[1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
}

void WriteU32Le(std::uint8_t* dst, std::uint32_t value) noexcept {
    dst[0] = static_cast<std::uint8_t>(value & 0xFFu);
    dst[1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
    dst[2] = static_cast<std::uint8_t>((value >> 16) & 0xFFu);
    dst[3] = static_cast<std::uint8_t>((value >> 24) & 0xFFu);
}

[[nodiscard]] std::uint16_t ReadU16Le(const std::uint8_t* src) noexcept {
    return static_cast<std::uint16_t>(src[0]) |
           (static_cast<std::uint16_t>(src[1]) << 8);
}

[[nodiscard]] std::uint32_t ReadU32Le(const std::uint8_t* src) noexcept {
    return static_cast<std::uint32_t>(src[0]) |
           (static_cast<std::uint32_t>(src[1]) << 8) |
           (static_cast<std::uint32_t>(src[2]) << 16) |
           (static_cast<std::uint32_t>(src[3]) << 24);
}

[[nodiscard]] bool EncodeFrameBytes(
    std::uint16_t protocolVersion,
    std::uint16_t code,
    const std::string& payload,
    std::vector<std::uint8_t>& outBytes,
    std::string& outError) {
    if (payload.size() > kMaxIpcPayloadBytes) {
        outError = "IPC payload exceeds kMaxIpcPayloadBytes";
        return false;
    }

    outBytes.resize(kIpcHeaderBytes + payload.size());
    WriteU32Le(outBytes.data(), kIpcMagic);
    WriteU16Le(outBytes.data() + 4, protocolVersion);
    WriteU16Le(outBytes.data() + 6, code);
    WriteU32Le(outBytes.data() + 8, static_cast<std::uint32_t>(payload.size()));
    if (!payload.empty()) {
        std::memcpy(outBytes.data() + kIpcHeaderBytes, payload.data(), payload.size());
    }
    return true;
}

}  // namespace

bool IsValidLocalPipeName(std::wstring_view pipeName) noexcept {
    constexpr std::wstring_view kLocalPrefix = L"\\\\.\\pipe\\";
    if (pipeName.size() <= kLocalPrefix.size() || pipeName.size() > 240) {
        return false;
    }
    if (pipeName.substr(0, kLocalPrefix.size()) != kLocalPrefix) {
        return false;
    }
    const std::wstring_view suffix = pipeName.substr(kLocalPrefix.size());
    if (suffix.find(L"..") != std::wstring_view::npos) {
        return false;
    }
    for (wchar_t ch : suffix) {
        const bool ok =
            (ch >= L'a' && ch <= L'z') ||
            (ch >= L'A' && ch <= L'Z') ||
            (ch >= L'0' && ch <= L'9') ||
            ch == L'_' || ch == L'-' || ch == L'.';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool IsAllowedCommand(std::uint16_t commandRaw) noexcept {
    switch (static_cast<IpcCommand>(commandRaw)) {
        case IpcCommand::Ping:
        case IpcCommand::GetSnapshot:
        case IpcCommand::GetProfile:
        case IpcCommand::SetProfile:
            return true;
        default:
            return false;
    }
}

bool EncodeRequest(
    const IpcRequestFrame& request,
    std::vector<std::uint8_t>& outBytes,
    std::string& outError) {
    return EncodeFrameBytes(
        request.protocolVersion, request.commandRaw, request.payload, outBytes, outError);
}

IpcStatus DecodeAndValidateRequest(
    const std::uint8_t* headerBytes,
    std::size_t headerSize,
    std::uint32_t& outPayloadLength,
    IpcRequestFrame& outRequest,
    std::string& outError) {
    outPayloadLength = 0;
    if (headerBytes == nullptr || headerSize != kIpcHeaderBytes) {
        outError = "Invalid IPC request header size";
        return IpcStatus::InvalidMessage;
    }

    const std::uint32_t magic = ReadU32Le(headerBytes);
    if (magic != kIpcMagic) {
        outError = "Invalid IPC magic header";
        return IpcStatus::InvalidMessage;
    }

    const std::uint16_t version = ReadU16Le(headerBytes + 4);
    if (version != kIpcProtocolVersion) {
        outError = "Unsupported IPC protocol version";
        return IpcStatus::UnsupportedVersion;
    }

    const std::uint16_t commandRaw = ReadU16Le(headerBytes + 6);
    if (!IsAllowedCommand(commandRaw)) {
        outError = "Command rejected by IPC allowlist";
        return IpcStatus::CommandNotAllowed;
    }

    const std::uint32_t payloadLength = ReadU32Le(headerBytes + 8);
    if (payloadLength > kMaxIpcPayloadBytes) {
        outError = "IPC payload exceeds maximum size limit";
        return IpcStatus::PayloadTooLarge;
    }

    outPayloadLength = payloadLength;
    outRequest.protocolVersion = version;
    outRequest.commandRaw = commandRaw;
    outRequest.payload.clear();
    return IpcStatus::Ok;
}

bool EncodeResponse(
    const IpcResponseFrame& response,
    std::vector<std::uint8_t>& outBytes,
    std::string& outError) {
    return EncodeFrameBytes(
        response.protocolVersion,
        static_cast<std::uint16_t>(response.status),
        response.payload,
        outBytes,
        outError);
}

bool DecodeResponseHeader(
    const std::uint8_t* headerBytes,
    std::size_t headerSize,
    IpcResponseFrame& outResponse,
    std::uint32_t& outPayloadLength,
    std::string& outError) {
    outPayloadLength = 0;
    if (headerBytes == nullptr || headerSize != kIpcHeaderBytes) {
        outError = "Invalid IPC response header size";
        return false;
    }

    if (ReadU32Le(headerBytes) != kIpcMagic) {
        outError = "Invalid IPC response magic";
        return false;
    }

    const std::uint16_t version = ReadU16Le(headerBytes + 4);
    if (version != kIpcProtocolVersion) {
        outError = "Unsupported IPC response protocol version";
        return false;
    }

    const std::uint32_t payloadLength = ReadU32Le(headerBytes + 8);
    if (payloadLength > kMaxIpcPayloadBytes) {
        outError = "IPC response payload exceeds size limit";
        return false;
    }

    outResponse.protocolVersion = version;
    outResponse.status = static_cast<IpcStatus>(ReadU16Le(headerBytes + 6));
    outResponse.payload.clear();
    outPayloadLength = payloadLength;
    return true;
}

}  // namespace unifierram::service
