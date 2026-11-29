#include "unifierram_sdk.h"

#include "core/hardware/adapter_discovery.hpp"
#include "core/memory/policy_engine.hpp"
#include "core/memory/pressure_detector.hpp"
#include "core/optimization/profiles.hpp"
#include "core/safety/safety_controller.hpp"
#include "core/safety/safety_limits.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct UnifierRamContext {
    unifierram::hardware::DxgiD3d12HardwareProbe probe;
    unifierram::optimization::ProfileManager profiles;
    unifierram::memory::PressureDetector detector;
    unifierram::memory::PolicyEngine policy;
    std::unique_ptr<unifierram::safety::SafetyController> safetyController;
    std::mutex mutex;

    explicit UnifierRamContext(const unifierram::optimization::WorkloadProfile& activeProfile)
        : detector(activeProfile.pressureThresholds),
          safetyController(
              std::make_unique<unifierram::safety::SafetyController>(activeProfile.safetyConfig)) {}
};

namespace {

void CopyFixedString(char* dst, std::size_t dstSize, const std::string& src) noexcept {
    if (dst == nullptr || dstSize == 0) {
        return;
    }
    const std::size_t count = std::min(dstSize - 1, src.size());
    if (count > 0) {
        std::memcpy(dst, src.data(), count);
    }
    dst[count] = '\0';
}

UnifierRamPressureLevel MapPressure(unifierram::memory::PressureLevel level) noexcept {
    switch (level) {
        case unifierram::memory::PressureLevel::Normal:
            return UNIFIERRAM_PRESSURE_NORMAL;
        case unifierram::memory::PressureLevel::Warning:
            return UNIFIERRAM_PRESSURE_WARNING;
        case unifierram::memory::PressureLevel::Critical:
            return UNIFIERRAM_PRESSURE_CRITICAL;
        case unifierram::memory::PressureLevel::Unknown:
        default:
            return UNIFIERRAM_PRESSURE_UNKNOWN;
    }
}

UnifierRamRecommendationAction MapAction(unifierram::memory::RecommendationAction action) noexcept {
    switch (action) {
        case unifierram::memory::RecommendationAction::ReuseOwnedResources:
            return UNIFIERRAM_ACTION_REUSE_OWNED_RESOURCES;
        case unifierram::memory::RecommendationAction::ReleaseUnusedResources:
            return UNIFIERRAM_ACTION_RELEASE_UNUSED_RESOURCES;
        case unifierram::memory::RecommendationAction::AvoidSharedMemoryGrowth:
            return UNIFIERRAM_ACTION_AVOID_SHARED_MEMORY_GROWTH;
        case unifierram::memory::RecommendationAction::None:
        default:
            return UNIFIERRAM_ACTION_NONE;
    }
}

}  // namespace

UnifierRamStatus unifierram_create(
    uint32_t api_version,
    const char* profile_name,
    UnifierRamContext** out_ctx) {
    if (out_ctx == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    *out_ctx = nullptr;
    if (api_version != UNIFIERRAM_SDK_API_VERSION) {
        return UNIFIERRAM_STATUS_UNSUPPORTED_VERSION;
    }

    unifierram::optimization::ProfileManager tempProfiles;
    if (profile_name != nullptr && profile_name[0] != '\0') {
        if (!tempProfiles.SetActiveProfileByName(profile_name)) {
            return UNIFIERRAM_STATUS_INVALID_ARG;
        }
    }

    auto ctx = std::make_unique<UnifierRamContext>(tempProfiles.ActiveProfile());
    if (profile_name != nullptr && profile_name[0] != '\0') {
        (void)ctx->profiles.SetActiveProfileByName(profile_name);
    }

    *out_ctx = ctx.release();
    return UNIFIERRAM_STATUS_OK;
}

void unifierram_destroy(UnifierRamContext* ctx) {
    delete ctx;
}

UnifierRamStatus unifierram_get_adapter_count(
    UnifierRamContext* ctx,
    uint32_t* out_count) {
    if (ctx == nullptr || out_count == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    std::vector<unifierram::hardware::AdapterStaticInfo> adapters;
    std::vector<std::string> warnings;
    if (!ctx->probe.EnumerateAdapters(false, adapters, warnings)) {
        return UNIFIERRAM_STATUS_PROBE_FAILED;
    }
    *out_count = static_cast<uint32_t>(adapters.size());
    return UNIFIERRAM_STATUS_OK;
}

UnifierRamStatus unifierram_get_adapter_info(
    UnifierRamContext* ctx,
    uint32_t adapter_index,
    UnifierRamAdapterInfo* out_info) {
    if (ctx == nullptr || out_info == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    std::memset(out_info, 0, sizeof(*out_info));

    std::vector<unifierram::hardware::AdapterStaticInfo> staticAdapters;
    std::vector<unifierram::hardware::AdapterMemorySample> memorySamples;
    std::vector<std::string> warnings;
    if (!ctx->probe.EnumerateAdapters(true, staticAdapters, warnings) ||
        !ctx->probe.CaptureMemorySamples(true, memorySamples, warnings)) {
        return UNIFIERRAM_STATUS_PROBE_FAILED;
    }

    if (!unifierram::safety::IsValidAdapterIndex(adapter_index, staticAdapters.size()) ||
        adapter_index >= memorySamples.size()) {
        return UNIFIERRAM_STATUS_OUT_OF_RANGE;
    }

    const auto& stat = staticAdapters[adapter_index];
    const auto& sample = memorySamples[adapter_index];

    out_info->adapter_index = stat.adapterIndex;
    out_info->vendor_id = stat.vendorId;
    out_info->device_id = stat.deviceId;
    out_info->luid_low = stat.luid.lowPart;
    out_info->luid_high = stat.luid.highPart;
    out_info->dedicated_video_bytes = stat.dedicatedVideoMemoryBytes;
    out_info->dedicated_system_bytes = stat.dedicatedSystemMemoryBytes;
    out_info->shared_system_bytes = stat.sharedSystemMemoryBytes;
    out_info->is_software = (stat.kind == unifierram::hardware::AdapterKind::Software) ? 1 : 0;
    out_info->d3d12_supported = stat.d3d12Architecture.supported ? 1 : 0;
    out_info->uma = stat.d3d12Architecture.uma ? 1 : 0;
    out_info->cache_coherent_uma = stat.d3d12Architecture.cacheCoherentUma ? 1 : 0;
    out_info->local_budget_supported = sample.localSegment.supported ? 1 : 0;
    out_info->non_local_budget_supported = sample.nonLocalSegment.supported ? 1 : 0;
    out_info->local_budget_bytes = sample.localSegment.budgetBytes;
    out_info->local_usage_bytes = sample.localSegment.currentUsageBytes;
    out_info->non_local_budget_bytes = sample.nonLocalSegment.budgetBytes;
    out_info->non_local_usage_bytes = sample.nonLocalSegment.currentUsageBytes;
    CopyFixedString(out_info->description, sizeof(out_info->description), stat.description);
    return UNIFIERRAM_STATUS_OK;
}

UnifierRamStatus unifierram_evaluate_advisory(
    UnifierRamContext* ctx,
    uint32_t adapter_index,
    UnifierRamAdvisory* out_advisory) {
    if (ctx == nullptr || out_advisory == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    std::memset(out_advisory, 0, sizeof(*out_advisory));

    unifierram::hardware::SystemMemorySnapshot sys{};
    if (!ctx->probe.QuerySystemMemory(sys)) {
        return UNIFIERRAM_STATUS_PROBE_FAILED;
    }

    std::vector<unifierram::hardware::AdapterMemorySample> samples;
    std::vector<std::string> warnings;
    if (!ctx->probe.CaptureMemorySamples(true, samples, warnings)) {
        return UNIFIERRAM_STATUS_PROBE_FAILED;
    }

    if (!unifierram::safety::IsValidAdapterIndex(adapter_index, samples.size())) {
        return UNIFIERRAM_STATUS_OUT_OF_RANGE;
    }

    const auto now = std::chrono::steady_clock::now();
    std::scoped_lock lock(ctx->mutex);
    const auto eval = ctx->detector.EvaluateAdapter(samples[adapter_index], sys, now, now);
    const auto rec = ctx->policy.Recommend(samples[adapter_index], sys, eval);

    out_advisory->adapter_index = adapter_index;
    out_advisory->pressure_level = MapPressure(eval.level);
    out_advisory->action = MapAction(rec.primaryAction);
    out_advisory->allow_shared_memory_increase = rec.allowSharedMemoryIncrease ? 1 : 0;
    out_advisory->system_ram_critically_low = eval.systemRamCriticallyLow ? 1 : 0;
    out_advisory->system_total_physical_bytes = sys.totalPhysicalBytes;
    out_advisory->system_available_physical_bytes = sys.availablePhysicalBytes;
    CopyFixedString(out_advisory->reason, sizeof(out_advisory->reason), rec.reason);
    return UNIFIERRAM_STATUS_OK;
}

UnifierRamStatus unifierram_begin_owned_allocation(
    UnifierRamContext* ctx,
    uint64_t bytes) {
    if (ctx == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    unifierram::hardware::SystemMemorySnapshot sys{};
    if (!ctx->probe.QuerySystemMemory(sys)) {
        return UNIFIERRAM_STATUS_PROBE_FAILED;
    }
    const auto decision = ctx->safetyController->TryReserve(bytes, sys);
    return decision.safeToProceed ? UNIFIERRAM_STATUS_OK : UNIFIERRAM_STATUS_SAFETY_BLOCKED;
}

UnifierRamStatus unifierram_end_owned_allocation(
    UnifierRamContext* ctx,
    uint64_t bytes) {
    if (ctx == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    ctx->safetyController->ReleaseReservation(bytes);
    return UNIFIERRAM_STATUS_OK;
}

UnifierRamStatus unifierram_get_active_managed_bytes(
    UnifierRamContext* ctx,
    uint64_t* out_bytes) {
    if (ctx == nullptr || out_bytes == nullptr) {
        return UNIFIERRAM_STATUS_INVALID_ARG;
    }
    *out_bytes = ctx->safetyController->ActiveManagedBytes();
    return UNIFIERRAM_STATUS_OK;
}
