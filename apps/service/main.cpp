#include <windows.h>

#include "apps/service/service_host.hpp"
#include "core/hardware/adapter_discovery.hpp"
#include "core/safety/com_utils.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

std::atomic<bool> gStopRequested{false};

BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
        gStopRequested.store(true, std::memory_order_release);
        return TRUE;
    }
    return FALSE;
}

bool ParseUInt32(const char* text, std::uint32_t& outValue) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (end == text || *end != '\0') {
        return false;
    }
    outValue = static_cast<std::uint32_t>(parsed);
    return true;
}

std::wstring AsciiToWide(std::string_view input) {
    std::wstring out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back(static_cast<wchar_t>(ch));
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

    unifierram::service::ServiceHostConfig cfg{};
    std::uint32_t durationSeconds = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::cout
                << "unifierRam Unprivileged Service Host (ACL-restricted Named Pipe IPC)\n"
                << "Usage:\n"
                << "  unifierRam_service_host.exe [--pipe <\\\\.\\pipe\\name>] [--profile <name>]\n"
                << "                              [--interval-ms <ms>] [--duration <seconds>]\n";
            return 0;
        }
        if (arg == "--pipe" && i + 1 < argc) {
            cfg.pipeName = AsciiToWide(argv[++i]);
        } else if (arg == "--profile" && i + 1 < argc) {
            cfg.initialProfile = argv[++i];
        } else if (arg == "--interval-ms" && i + 1 < argc) {
            std::uint32_t ms = 1000;
            if (!ParseUInt32(argv[++i], ms)) {
                std::cerr << "Invalid --interval-ms value.\n";
                return 1;
            }
            cfg.samplingInterval = std::chrono::milliseconds(ms);
        } else if (arg == "--duration" && i + 1 < argc) {
            if (!ParseUInt32(argv[++i], durationSeconds)) {
                std::cerr << "Invalid --duration value.\n";
                return 1;
            }
        } else {
            std::cerr << "Unknown or incomplete argument: " << arg << "\n";
            return 1;
        }
    }

    unifierram::hardware::DxgiD3d12HardwareProbe probe;
    unifierram::service::ServiceHost host(probe, cfg);
    std::string startErr;
    if (!host.Start(startErr)) {
        std::cerr << "[ERROR] Failed to start service host: " << startErr << "\n";
        return 1;
    }

    std::cout << "unifierRam Service Host listening on secured local pipe ("
              << unifierram::safety::WideToUtf8(host.PipeName()) << ").\n";
    if (durationSeconds > 0) {
        std::cout << "Running for " << durationSeconds << "s...\n";
    } else {
        std::cout << "Press Ctrl+C to stop.\n";
    }

    const auto start = std::chrono::steady_clock::now();
    while (!gStopRequested.load(std::memory_order_acquire)) {
        if (durationSeconds > 0 &&
            (std::chrono::steady_clock::now() - start) >= std::chrono::seconds(durationSeconds)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    host.Stop();
    std::cout << "unifierRam Service Host stopped cleanly.\n";
    return 0;
}
