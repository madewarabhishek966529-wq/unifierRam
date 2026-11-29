#include "tests/test_framework.hpp"

#include <windows.h>
#include <psapi.h>

#include "apps/service/ipc_protocol.hpp"
#include "apps/service/named_pipe_ipc.hpp"
#include "apps/service/service_host.hpp"
#include "core/hardware/adapter_discovery.hpp"
#include "core/memory/policy_engine.hpp"
#include "core/memory/pressure_detector.hpp"
#include "core/monitoring/telemetry_collector.hpp"
#include "core/monitoring/telemetry_pipeline.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace unifierram;
using namespace std::chrono_literals;

class SoakFakeProbe final : public hardware::IHardwareProbe {
public:
    mutable std::uint64_t cycle{0};

    bool QuerySystemMemory(hardware::SystemMemorySnapshot& outSystem) const override {
        const std::uint64_t step = cycle++;
        if (step % 50 == 17) {
            outSystem = hardware::SystemMemorySnapshot{};
            outSystem.valid = false;
            outSystem.win32Error = 1450;
            return false;
        }
        outSystem.valid = true;
        outSystem.totalPhysicalBytes = 16ULL * 1024 * 1024 * 1024;
        outSystem.availablePhysicalBytes =
            (step % 100 < 80) ? (8ULL * 1024 * 1024 * 1024) : (512ULL * 1024 * 1024);
        outSystem.memoryLoadPercent =
            static_cast<std::uint32_t>(
                100ULL - (outSystem.availablePhysicalBytes * 100ULL / outSystem.totalPhysicalBytes));
        return true;
    }

    bool EnumerateAdapters(
        bool /*queryD3d12Architecture*/,
        std::vector<hardware::AdapterStaticInfo>& outAdapters,
        std::vector<std::string>& /*outWarnings*/) const override {
        outAdapters.clear();
        hardware::AdapterStaticInfo igpu{};
        igpu.adapterIndex = 0;
        igpu.luid = {0x1111, 0};
        igpu.description = "Soak Integrated GPU";
        igpu.kind = hardware::AdapterKind::Hardware;
        igpu.d3d12Architecture.supported = true;
        igpu.d3d12Architecture.uma = true;
        igpu.d3d12Architecture.cacheCoherentUma = true;
        outAdapters.push_back(igpu);
        return true;
    }

    bool CaptureMemorySamples(
        bool /*queryD3d12Architecture*/,
        std::vector<hardware::AdapterMemorySample>& outSamples,
        std::vector<std::string>& outWarnings) const override {
        outSamples.clear();
        const std::uint64_t step = cycle;
        if (step % 73 == 19) {
            outWarnings.push_back("Transient simulated DXGI failure");
            return false;
        }

        hardware::AdapterMemorySample igpu{};
        igpu.adapterIndex = 0;
        igpu.luid = {0x1111, 0};
        igpu.description = "Soak Integrated GPU";
        igpu.kind = hardware::AdapterKind::Hardware;
        igpu.d3d12Architecture.supported = true;
        igpu.d3d12Architecture.uma = true;
        igpu.d3d12Architecture.cacheCoherentUma = true;
        igpu.localSegment.supported = true;
        igpu.localSegment.budgetBytes = 4ULL * 1024 * 1024 * 1024;
        igpu.localSegment.currentUsageBytes =
            ((step % 40) < 20) ? (3800ULL * 1024 * 1024) : (2000ULL * 1024 * 1024);
        outSamples.push_back(igpu);
        return true;
    }
};

std::wstring MakeUniquePipeName(const wchar_t* tag) {
    return std::wstring(L"\\\\.\\pipe\\unifierRam_") + tag + L"_" +
           std::to_wstring(GetCurrentProcessId());
}

}  // namespace

TEST(IpcProtocolSecurityTest, ValidatesPipeNamesAndRejectsBadFrames) {
    EXPECT_TRUE(service::IsValidLocalPipeName(L"\\\\.\\pipe\\unifierRam_telemetry_v1"));
    EXPECT_FALSE(service::IsValidLocalPipeName(L""));
    EXPECT_FALSE(service::IsValidLocalPipeName(L"\\\\.\\pipe\\"));
    EXPECT_FALSE(service::IsValidLocalPipeName(L"\\\\otherhost\\pipe\\unifierRam"));
    EXPECT_FALSE(service::IsValidLocalPipeName(L"\\\\.\\pipe\\..\\evil"));
    EXPECT_FALSE(service::IsValidLocalPipeName(L"\\\\.\\pipe\\bad/name"));

    EXPECT_TRUE(service::IsAllowedCommand(static_cast<std::uint16_t>(service::IpcCommand::Ping)));
    EXPECT_TRUE(service::IsAllowedCommand(static_cast<std::uint16_t>(service::IpcCommand::GetSnapshot)));
    EXPECT_FALSE(service::IsAllowedCommand(999));

    service::IpcRequestFrame req{};
    req.protocolVersion = service::kIpcProtocolVersion;
    req.commandRaw = static_cast<std::uint16_t>(service::IpcCommand::Ping);
    std::vector<std::uint8_t> encoded;
    std::string err;
    ASSERT_TRUE(service::EncodeRequest(req, encoded, err));

    std::uint32_t payloadLen = 0;
    service::IpcRequestFrame decoded{};
    EXPECT_EQ(
        static_cast<int>(service::DecodeAndValidateRequest(
            encoded.data(), encoded.size(), payloadLen, decoded, err)),
        static_cast<int>(service::IpcStatus::Ok));

    // Corrupt magic byte -> InvalidMessage
    auto badMagic = encoded;
    badMagic[0] = 0x00;
    EXPECT_EQ(
        static_cast<int>(service::DecodeAndValidateRequest(
            badMagic.data(), badMagic.size(), payloadLen, decoded, err)),
        static_cast<int>(service::IpcStatus::InvalidMessage));

    // Unsupported version -> UnsupportedVersion
    auto badVer = encoded;
    badVer[4] = 99;
    EXPECT_EQ(
        static_cast<int>(service::DecodeAndValidateRequest(
            badVer.data(), badVer.size(), payloadLen, decoded, err)),
        static_cast<int>(service::IpcStatus::UnsupportedVersion));

    // Disallowed command -> CommandNotAllowed
    auto badCmd = encoded;
    badCmd[6] = 0x7F;
    EXPECT_EQ(
        static_cast<int>(service::DecodeAndValidateRequest(
            badCmd.data(), badCmd.size(), payloadLen, decoded, err)),
        static_cast<int>(service::IpcStatus::CommandNotAllowed));

    // Oversized payload length -> PayloadTooLarge
    auto tooBig = encoded;
    tooBig[8] = 0xFF;
    tooBig[9] = 0xFF;
    EXPECT_EQ(
        static_cast<int>(service::DecodeAndValidateRequest(
            tooBig.data(), tooBig.size(), payloadLen, decoded, err)),
        static_cast<int>(service::IpcStatus::PayloadTooLarge));

    // Restrictive SDDL contains protected DACL targeting current user SID and SYSTEM, not Everyone (WD).
    std::wstring sddl;
    ASSERT_TRUE(service::BuildRestrictivePipeSddlForCurrentUser(sddl, err));
    EXPECT_TRUE(sddl.find(L"D:P(A;;GA;;;") == 0);
    EXPECT_TRUE(sddl.find(L"(A;;GA;;;SY)") != std::wstring::npos);
    EXPECT_TRUE(sddl.find(L"WD") == std::wstring::npos);
}

TEST(ServiceHostIpcIntegrationTest, ServesAuthenticatedClientsAndEnforcesAllowlists) {
    SoakFakeProbe fakeProbe;
    service::ServiceHostConfig cfg{};
    cfg.pipeName = MakeUniquePipeName(L"test_svc");
    cfg.samplingInterval = 100ms;
    cfg.pipelineCapacity = 32;
    cfg.initialProfile = "Balanced";

    service::ServiceHost host(fakeProbe, cfg);
    std::string err;
    ASSERT_TRUE(host.Start(err));
    ASSERT_TRUE(host.IsRunning());

    service::NamedPipeIpcClient client(cfg.pipeName);
    service::IpcResponseFrame resp{};

    ASSERT_TRUE(client.SendRequest(service::IpcCommand::Ping, "", resp, err));
    EXPECT_EQ(static_cast<int>(resp.status), static_cast<int>(service::IpcStatus::Ok));
    EXPECT_EQ(resp.payload, "unifierRam_service_v1");

    ASSERT_TRUE(client.SendRequest(service::IpcCommand::GetProfile, "", resp, err));
    EXPECT_EQ(static_cast<int>(resp.status), static_cast<int>(service::IpcStatus::Ok));
    EXPECT_TRUE(resp.payload.find("Balanced|") == 0);

    ASSERT_TRUE(client.SendRequest(service::IpcCommand::SetProfile, "Gaming", resp, err));
    EXPECT_EQ(static_cast<int>(resp.status), static_cast<int>(service::IpcStatus::Ok));
    EXPECT_EQ(resp.payload, "Gaming");

    ASSERT_TRUE(client.SendRequest(service::IpcCommand::SetProfile, "InvalidProfile", resp, err));
    EXPECT_EQ(static_cast<int>(resp.status), static_cast<int>(service::IpcStatus::InvalidArgument));

    ASSERT_TRUE(client.SendRequest(service::IpcCommand::GetSnapshot, "", resp, err));
    EXPECT_EQ(static_cast<int>(resp.status), static_cast<int>(service::IpcStatus::Ok));
    EXPECT_TRUE(resp.payload.find("\"available\":true") != std::string::npos);
    EXPECT_TRUE(resp.payload.find("Soak Integrated GPU") != std::string::npos);

    // Send raw frame with disallowed command ID 77 -> server rejects cleanly without disconnecting violently.
    service::IpcRequestFrame badReq{};
    badReq.protocolVersion = service::kIpcProtocolVersion;
    badReq.commandRaw = 77;
    std::vector<std::uint8_t> rawBytes;
    ASSERT_TRUE(service::EncodeRequest(badReq, rawBytes, err));
    ASSERT_TRUE(client.SendRawBytes(rawBytes, resp, err));
    EXPECT_EQ(
        static_cast<int>(resp.status),
        static_cast<int>(service::IpcStatus::CommandNotAllowed));

    host.Stop();
    EXPECT_FALSE(host.IsRunning());
}

TEST(SoakValidationTest, MaintainsBoundedPipelineAndMemoryUnderRepeatedCycles) {
    SoakFakeProbe probe;
    monitoring::BoundedTelemetryPipeline pipeline(64);
    monitoring::TelemetryCollector collector(
        probe, pipeline, monitoring::CollectorConfig{100ms, false});
    memory::PressureDetector detector{};
    memory::PolicyEngine policy;

    auto now = std::chrono::steady_clock::time_point{std::chrono::seconds(1000)};
    for (int i = 0; i < 2000; ++i) {
        auto snap = collector.CollectOnce();
        snap.capturedAtSteady = now;
        const auto evals = detector.EvaluateSnapshot(snap, now);
        for (std::size_t idx = 0; idx < evals.size(); ++idx) {
            const auto rec = policy.Recommend(snap.adapters[idx], snap.systemMemory, evals[idx]);
            EXPECT_TRUE(rec.advisoryOnly);
            if (evals[idx].systemRamCriticallyLow) {
                EXPECT_FALSE(rec.allowSharedMemoryIncrease);
            }
        }
        now += std::chrono::milliseconds(500);
    }

    EXPECT_EQ(pipeline.Size(), 64u);
    EXPECT_EQ(pipeline.DroppedCount(), 2000u - 64u);

    PROCESS_MEMORY_COUNTERS pmc{};
    ASSERT_TRUE(K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)));
    EXPECT_LT(pmc.WorkingSetSize, 100ULL * 1024ULL * 1024ULL);
}
