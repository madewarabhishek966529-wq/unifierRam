#pragma once

#include <windows.h>

#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace unifierram::safety {

/// Formats a Win32/COM HRESULT into a canonical 0xXXXXXXXX string.
[[nodiscard]] inline std::string FormatHResult(HRESULT hr) {
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0')
        << static_cast<std::uint32_t>(hr);
    return oss.str();
}

/// Formats a byte count using binary IEC units (B, KiB, MiB, GiB) alongside raw bytes.
[[nodiscard]] inline std::string FormatBytes(std::uint64_t bytes) {
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * kKiB;
    constexpr double kGiB = 1024.0 * kMiB;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    if (bytes >= static_cast<std::uint64_t>(kGiB)) {
        oss << (static_cast<double>(bytes) / kGiB) << " GiB";
    } else if (bytes >= static_cast<std::uint64_t>(kMiB)) {
        oss << (static_cast<double>(bytes) / kMiB) << " MiB";
    } else if (bytes >= static_cast<std::uint64_t>(kKiB)) {
        oss << (static_cast<double>(bytes) / kKiB) << " KiB";
    } else {
        oss << bytes << " B";
    }
    oss << " (" << bytes << " bytes)";
    return oss.str();
}

/// Safely converts a UTF-16 string view into UTF-8; returns "<unknown>" when empty.
[[nodiscard]] inline std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return "<unknown>";
    }

    const int wideLen = static_cast<int>(wide.size());
    const int required = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), wideLen, nullptr, 0, nullptr, nullptr);
    if (required <= 0) {
        return "<conversion failed>";
    }

    std::string utf8(static_cast<std::size_t>(required), '\0');
    const int written = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), wideLen, utf8.data(), required, nullptr, nullptr);
    if (written <= 0) {
        return "<conversion failed>";
    }
    return utf8;
}

}  // namespace unifierram::safety
