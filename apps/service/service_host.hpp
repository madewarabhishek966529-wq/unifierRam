#pragma once

#include "apps/service/named_pipe_ipc.hpp"
#include "core/hardware/adapter_discovery.hpp"
#include "core/memory/policy_engine.hpp"
#include "core/memory/pressure_detector.hpp"
#include "core/monitoring/telemetry_collector.hpp"
#include "core/monitoring/telemetry_pipeline.hpp"
#include "core/optimization/profiles.hpp"
#include "core/safety/safety_limits.hpp"

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>

namespace unifierram::service {

struct ServiceHostConfig {
    std::wstring pipeName{L"\\\\.\\pipe\\unifierRam_telemetry_v1"};
    std::chrono::milliseconds samplingInterval{safety::kDefaultSamplingInterval};
    std::size_t pipelineCapacity{safety::kDefaultTelemetryCapacity};
    std::string initialProfile{"Balanced"};
    bool queryD3d12Architecture{true};
};

/// Unprivileged background telemetry & policy host exposing read-only telemetry
/// and allowlisted profile queries over an ACL-hardened local named pipe.
class ServiceHost {
public:
    ServiceHost(const hardware::IHardwareProbe& probe, ServiceHostConfig config = {});
    ~ServiceHost();

    ServiceHost(const ServiceHost&) = delete;
    ServiceHost& operator=(const ServiceHost&) = delete;

    [[nodiscard]] bool Start(std::string& outError);
    void Stop();

    [[nodiscard]] bool IsRunning() const noexcept;
    [[nodiscard]] const std::wstring& PipeName() const noexcept;
    [[nodiscard]] std::size_t RetainedSnapshotCount() const noexcept;

private:
    [[nodiscard]] IpcResponseFrame HandleIpcCommand(
        IpcCommand command,
        const std::string& payload);

    [[nodiscard]] std::string SerializeLatestSnapshotJson();

    const hardware::IHardwareProbe& probe_;
    ServiceHostConfig config_;
    monitoring::BoundedTelemetryPipeline pipeline_;
    monitoring::TelemetryCollector collector_;

    std::mutex stateMutex_;
    optimization::ProfileManager profiles_;
    memory::PressureDetector detector_;
    memory::PolicyEngine policy_;

    std::unique_ptr<NamedPipeIpcServer> ipcServer_;
};

}  // namespace unifierram::service
