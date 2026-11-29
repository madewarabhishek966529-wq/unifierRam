#pragma once

#include "core/hardware/adapter_discovery.hpp"
#include "core/optimization/benchmark_lab.hpp"
#include "core/safety/safety_controller.hpp"

#include <cstdint>
#include <string>

namespace unifierram::graphics {

struct ExperimentConfig {
    std::uint32_t targetAdapterIndex{0};
    std::uint32_t iterations{30};
    std::uint64_t bufferSizeBytes{2ULL * 1024ULL * 1024ULL};
    std::uint32_t workingSetBuffers{4};
    std::string profileName{"Balanced"};
};

struct ExperimentExecutionResult {
    bool success{false};
    bool fellBackToNoOp{false};
    std::string statusMessage;
    hardware::AdapterStaticInfo adapter{};
    optimization::BenchmarkComparison comparison{};
};

/// Executes bounded, reproducible D3D12 resource placement & reuse experiments
/// against a committed-resource baseline on a selected DXGI adapter.
class D3d12ExperimentRunner {
public:
    static constexpr std::uint32_t kMaxIterations = 1000;
    static constexpr std::uint32_t kMaxWorkingSetBuffers = 32;

    [[nodiscard]] ExperimentExecutionResult Run(
        const ExperimentConfig& config,
        const hardware::IHardwareProbe& hardwareProbe,
        safety::SafetyController& safetyController) const;
};

}  // namespace unifierram::graphics
