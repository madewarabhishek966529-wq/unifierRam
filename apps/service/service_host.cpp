#include "apps/service/service_host.hpp"

#include <chrono>
#include <sstream>

namespace unifierram::service {
namespace {

[[nodiscard]] std::string EscapeJson(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (char ch : input) {
        switch (ch) {
            case '\"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                out.push_back(ch);
                break;
        }
    }
    return out;
}

}  // namespace

ServiceHost::ServiceHost(const hardware::IHardwareProbe& probe, ServiceHostConfig config)
    : probe_(probe),
      config_(std::move(config)),
      pipeline_(config_.pipelineCapacity),
      collector_(
          probe_,
          pipeline_,
          monitoring::CollectorConfig{config_.samplingInterval, config_.queryD3d12Architecture}) {
    if (!config_.initialProfile.empty()) {
        (void)profiles_.SetActiveProfileByName(config_.initialProfile);
    }
    detector_ = memory::PressureDetector(profiles_.ActiveProfile().pressureThresholds);
}

ServiceHost::~ServiceHost() {
    Stop();
}

bool ServiceHost::Start(std::string& outError) {
    if (ipcServer_ && ipcServer_->IsRunning()) {
        return true;
    }

    // Seed an initial snapshot so immediate GetSnapshot queries have fresh data.
    (void)collector_.CollectOnce();
    collector_.Start();

    ipcServer_ = std::make_unique<NamedPipeIpcServer>(
        config_.pipeName,
        [this](IpcCommand cmd, const std::string& payload) {
            return HandleIpcCommand(cmd, payload);
        });

    if (!ipcServer_->Start(outError)) {
        collector_.Stop();
        ipcServer_.reset();
        return false;
    }

    return true;
}

void ServiceHost::Stop() {
    if (ipcServer_) {
        ipcServer_->Stop();
        ipcServer_.reset();
    }
    collector_.Stop();
}

bool ServiceHost::IsRunning() const noexcept {
    return collector_.IsRunning() && ipcServer_ && ipcServer_->IsRunning();
}

const std::wstring& ServiceHost::PipeName() const noexcept {
    return config_.pipeName;
}

std::size_t ServiceHost::RetainedSnapshotCount() const noexcept {
    return pipeline_.Size();
}

IpcResponseFrame ServiceHost::HandleIpcCommand(
    IpcCommand command,
    const std::string& payload) {
    IpcResponseFrame resp{};
    resp.protocolVersion = kIpcProtocolVersion;

    switch (command) {
        case IpcCommand::Ping:
            resp.status = IpcStatus::Ok;
            resp.payload = "unifierRam_service_v1";
            return resp;

        case IpcCommand::GetProfile: {
            std::scoped_lock lock(stateMutex_);
            resp.status = IpcStatus::Ok;
            resp.payload = profiles_.ActiveProfile().name + "|" +
                           std::to_string(collector_.Interval().count());
            return resp;
        }

        case IpcCommand::SetProfile: {
            if (payload.empty() || payload.size() > 32) {
                resp.status = IpcStatus::InvalidArgument;
                resp.payload = "Invalid profile name length";
                return resp;
            }
            std::scoped_lock lock(stateMutex_);
            if (!profiles_.SetActiveProfileByName(payload)) {
                resp.status = IpcStatus::InvalidArgument;
                resp.payload = "Unknown profile; expected Balanced, Gaming, Productivity, or AI";
                return resp;
            }
            detector_ = memory::PressureDetector(profiles_.ActiveProfile().pressureThresholds);
            resp.status = IpcStatus::Ok;
            resp.payload = profiles_.ActiveProfile().name;
            return resp;
        }

        case IpcCommand::GetSnapshot: {
            std::string json = SerializeLatestSnapshotJson();
            if (json.size() > kMaxIpcPayloadBytes) {
                resp.status = IpcStatus::PayloadTooLarge;
                resp.payload = "Serialized snapshot exceeds IPC message limit";
                return resp;
            }
            resp.status = IpcStatus::Ok;
            resp.payload = std::move(json);
            return resp;
        }

        default:
            resp.status = IpcStatus::CommandNotAllowed;
            resp.payload = "Command not in allowlist";
            return resp;
    }
}

std::string ServiceHost::SerializeLatestSnapshotJson() {
    const auto latest = pipeline_.Latest();
    if (!latest.has_value()) {
        return "{\"available\":false}";
    }

    const auto now = std::chrono::steady_clock::now();
    std::scoped_lock lock(stateMutex_);
    const auto evals = detector_.EvaluateSnapshot(*latest, now);

    std::ostringstream oss;
    oss << "{\"available\":true"
        << ",\"sequenceId\":" << latest->sequenceId
        << ",\"profile\":\"" << EscapeJson(profiles_.ActiveProfile().name) << "\""
        << ",\"systemRamValid\":" << (latest->systemMemory.valid ? "true" : "false")
        << ",\"totalPhysicalBytes\":" << latest->systemMemory.totalPhysicalBytes
        << ",\"availablePhysicalBytes\":" << latest->systemMemory.availablePhysicalBytes
        << ",\"memoryLoadPercent\":" << latest->systemMemory.memoryLoadPercent
        << ",\"adapters\":[";

    for (std::size_t i = 0; i < latest->adapters.size(); ++i) {
        const auto& adapter = latest->adapters[i];
        const auto& eval = evals[i];
        const auto rec = policy_.Recommend(adapter, latest->systemMemory, eval);
        if (i > 0) {
            oss << ",";
        }
        oss << "{\"index\":" << adapter.adapterIndex
            << ",\"description\":\"" << EscapeJson(adapter.description) << "\""
            << ",\"uma\":" << (adapter.d3d12Architecture.uma ? "true" : "false")
            << ",\"cacheCoherentUma\":"
            << (adapter.d3d12Architecture.cacheCoherentUma ? "true" : "false")
            << ",\"localSupported\":" << (adapter.localSegment.supported ? "true" : "false")
            << ",\"localBudgetBytes\":" << adapter.localSegment.budgetBytes
            << ",\"localUsageBytes\":" << adapter.localSegment.currentUsageBytes
            << ",\"pressure\":\"" << memory::ToString(eval.level) << "\""
            << ",\"action\":\"" << memory::ToString(rec.primaryAction) << "\""
            << ",\"allowSharedGrowth\":" << (rec.allowSharedMemoryIncrease ? "true" : "false")
            << "}";
    }
    oss << "]}";
    return oss.str();
}

}  // namespace unifierram::service
