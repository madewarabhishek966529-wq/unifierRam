#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

using Microsoft::WRL::ComPtr;

std::string FormatHResult(HRESULT hr) {
    std::ostringstream oss;
    oss << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0')
        << static_cast<uint32_t>(hr);
    return oss.str();
}

std::string FormatBytes(uint64_t bytes) {
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * kKiB;
    constexpr double kGiB = 1024.0 * kMiB;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    if (bytes >= static_cast<uint64_t>(kGiB)) {
        oss << (static_cast<double>(bytes) / kGiB) << " GiB";
    } else if (bytes >= static_cast<uint64_t>(kMiB)) {
        oss << (static_cast<double>(bytes) / kMiB) << " MiB";
    } else if (bytes >= static_cast<uint64_t>(kKiB)) {
        oss << (static_cast<double>(bytes) / kKiB) << " KiB";
    } else {
        oss << bytes << " B";
    }
    oss << " (" << bytes << " bytes)";
    return oss.str();
}

std::string WideToUtf8(const wchar_t* wide) {
    if (wide == nullptr || wide[0] == L'\0') {
        return "<unknown>";
    }

    const int required = WideCharToMultiByte(
        CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (required <= 1) {
        return "<conversion failed>";
    }

    std::string utf8(static_cast<size_t>(required - 1), '\0');
    const int written = WideCharToMultiByte(
        CP_UTF8, 0, wide, -1, utf8.data(), required, nullptr, nullptr);
    if (written <= 0) {
        return "<conversion failed>";
    }
    return utf8;
}

std::string FormatAdapterFlags(UINT flags) {
    if (flags == DXGI_ADAPTER_FLAG_NONE) {
        return "Hardware";
    }

    std::ostringstream oss;
    bool first = true;
    auto append = [&](const char* label) {
        if (!first) {
            oss << " | ";
        }
        oss << label;
        first = false;
    };

    if ((flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
        append("Software");
    } else {
        append("Hardware");
    }
    if ((flags & DXGI_ADAPTER_FLAG_REMOTE) != 0) {
        append("Remote");
    }

    return oss.str();
}

bool PrintSystemMemory() {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        const DWORD err = GetLastError();
        std::cerr << "[ERROR] GlobalMemoryStatusEx failed with Win32 error " << err << "\n";
        return false;
    }

    std::cout << "=== System Physical Memory ===\n";
    std::cout << "  Memory Load       : " << status.dwMemoryLoad << "%\n";
    std::cout << "  Total Physical RAM: " << FormatBytes(status.ullTotalPhys) << "\n";
    std::cout << "  Avail Physical RAM: " << FormatBytes(status.ullAvailPhys) << "\n";
    std::cout << "  Total Commit Limit: " << FormatBytes(status.ullTotalPageFile) << "\n";
    std::cout << "  Avail Commit      : " << FormatBytes(status.ullAvailPageFile) << "\n\n";
    return true;
}

void PrintVideoSegmentBudget(
    const char* segmentLabel,
    IDXGIAdapter3* adapter3,
    DXGI_MEMORY_SEGMENT_GROUP segmentGroup) {
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    const HRESULT hr = adapter3->QueryVideoMemoryInfo(0, segmentGroup, &info);
    if (FAILED(hr)) {
        std::cout << "  " << segmentLabel << " Memory Budget : unsupported (QueryVideoMemoryInfo failed, HRESULT "
                  << FormatHResult(hr) << ")\n";
        return;
    }

    std::cout << "  " << segmentLabel << " Segment (current process):\n";
    std::cout << "    Budget          : " << FormatBytes(info.Budget) << "\n";
    std::cout << "    Current Usage   : " << FormatBytes(info.CurrentUsage) << "\n";
    std::cout << "    Avail Reserve   : " << FormatBytes(info.AvailableForReservation) << "\n";
    std::cout << "    Current Reserve : " << FormatBytes(info.CurrentReservation) << "\n";
}

bool PrintAdapters() {
    ComPtr<IDXGIFactory1> factory;
    const HRESULT factoryHr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(factoryHr) || !factory) {
        std::cerr << "[ERROR] CreateDXGIFactory1 failed with HRESULT "
                  << FormatHResult(factoryHr) << "\n";
        return false;
    }

    std::cout << "=== DXGI Display Adapters ===\n";
    UINT adapterCount = 0;

    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter1;
        const HRESULT enumHr = factory->EnumAdapters1(index, &adapter1);
        if (enumHr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(enumHr) || !adapter1) {
            std::cerr << "[WARN] EnumAdapters1(" << index << ") failed with HRESULT "
                      << FormatHResult(enumHr) << "\n";
            break;
        }

        ++adapterCount;
        DXGI_ADAPTER_DESC1 desc{};
        const HRESULT descHr = adapter1->GetDesc1(&desc);
        if (FAILED(descHr)) {
            std::cout << "Adapter [" << index << "]: GetDesc1 failed (HRESULT "
                      << FormatHResult(descHr) << ")\n\n";
            continue;
        }

        std::cout << "Adapter [" << index << "]: " << WideToUtf8(desc.Description) << "\n";
        std::cout << "  Type              : " << FormatAdapterFlags(desc.Flags) << "\n";
        std::cout << "  Vendor / Device   : 0x" << std::uppercase << std::hex
                  << std::setw(4) << std::setfill('0') << desc.VendorId
                  << " / 0x" << std::setw(4) << std::setfill('0') << desc.DeviceId
                  << std::dec << " (Rev " << desc.Revision << ")\n";
        std::cout << "  Adapter LUID      : 0x" << std::uppercase << std::hex
                  << std::setw(8) << std::setfill('0') << static_cast<uint32_t>(desc.AdapterLuid.HighPart)
                  << ":" << std::setw(8) << std::setfill('0') << desc.AdapterLuid.LowPart
                  << std::dec << "\n";
        std::cout << "  Dedicated Video   : " << FormatBytes(desc.DedicatedVideoMemory) << "\n";
        std::cout << "  Dedicated System  : " << FormatBytes(desc.DedicatedSystemMemory) << "\n";
        std::cout << "  Shared System     : " << FormatBytes(desc.SharedSystemMemory) << "\n";

        ComPtr<IDXGIAdapter3> adapter3;
        const HRESULT qiHr = adapter1.As(&adapter3);
        if (FAILED(qiHr) || !adapter3) {
            const std::string hrText = FormatHResult(qiHr);
            std::cout << "  Local Memory Budget     : unsupported (IDXGIAdapter3 unavailable, HRESULT "
                      << hrText << ")\n";
            std::cout << "  Non-Local Memory Budget : unsupported (IDXGIAdapter3 unavailable, HRESULT "
                      << hrText << ")\n\n";
            continue;
        }

        PrintVideoSegmentBudget("Local", adapter3.Get(), DXGI_MEMORY_SEGMENT_GROUP_LOCAL);
        PrintVideoSegmentBudget("Non-Local", adapter3.Get(), DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL);
        std::cout << "\n";
    }

    if (adapterCount == 0) {
        std::cout << "  No DXGI adapters enumerated.\n\n";
    }

    return true;
}

}  // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);

    std::cout << "unifierRam Hardware & Memory Inventory Probe (Milestone 1)\n";
    std::cout << "==========================================================\n\n";

    const bool ramOk = PrintSystemMemory();
    const bool dxgiOk = PrintAdapters();

    return (ramOk && dxgiOk) ? 0 : 1;
}
