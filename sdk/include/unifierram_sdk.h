#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#if defined(UNIFIERRAM_SDK_SHARED_EXPORTS)
#define UNIFIERRAM_API __declspec(dllexport)
#elif defined(UNIFIERRAM_SDK_USE_SHARED)
#define UNIFIERRAM_API __declspec(dllimport)
#else
#define UNIFIERRAM_API
#endif
#else
#define UNIFIERRAM_API
#endif

#define UNIFIERRAM_SDK_API_VERSION 1u

typedef struct UnifierRamContext UnifierRamContext;

typedef enum UnifierRamStatus {
    UNIFIERRAM_STATUS_OK = 0,
    UNIFIERRAM_STATUS_INVALID_ARG = 1,
    UNIFIERRAM_STATUS_UNSUPPORTED_VERSION = 2,
    UNIFIERRAM_STATUS_OUT_OF_RANGE = 3,
    UNIFIERRAM_STATUS_PROBE_FAILED = 4,
    UNIFIERRAM_STATUS_SAFETY_BLOCKED = 5
} UnifierRamStatus;

typedef enum UnifierRamPressureLevel {
    UNIFIERRAM_PRESSURE_UNKNOWN = 0,
    UNIFIERRAM_PRESSURE_NORMAL = 1,
    UNIFIERRAM_PRESSURE_WARNING = 2,
    UNIFIERRAM_PRESSURE_CRITICAL = 3
} UnifierRamPressureLevel;

typedef enum UnifierRamRecommendationAction {
    UNIFIERRAM_ACTION_NONE = 0,
    UNIFIERRAM_ACTION_REUSE_OWNED_RESOURCES = 1,
    UNIFIERRAM_ACTION_RELEASE_UNUSED_RESOURCES = 2,
    UNIFIERRAM_ACTION_AVOID_SHARED_MEMORY_GROWTH = 3
} UnifierRamRecommendationAction;

typedef struct UnifierRamAdapterInfo {
    uint32_t adapter_index;
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t luid_low;
    int32_t luid_high;
    uint64_t dedicated_video_bytes;
    uint64_t dedicated_system_bytes;
    uint64_t shared_system_bytes;
    uint8_t is_software;
    uint8_t d3d12_supported;
    uint8_t uma;
    uint8_t cache_coherent_uma;
    uint8_t local_budget_supported;
    uint8_t non_local_budget_supported;
    uint64_t local_budget_bytes;
    uint64_t local_usage_bytes;
    uint64_t non_local_budget_bytes;
    uint64_t non_local_usage_bytes;
    char description[128];
} UnifierRamAdapterInfo;

typedef struct UnifierRamAdvisory {
    uint32_t adapter_index;
    UnifierRamPressureLevel pressure_level;
    UnifierRamRecommendationAction action;
    uint8_t allow_shared_memory_increase;
    uint8_t system_ram_critically_low;
    uint64_t system_total_physical_bytes;
    uint64_t system_available_physical_bytes;
    char reason[256];
} UnifierRamAdvisory;

UNIFIERRAM_API UnifierRamStatus unifierram_create(
    uint32_t api_version,
    const char* profile_name,
    UnifierRamContext** out_ctx);

UNIFIERRAM_API void unifierram_destroy(UnifierRamContext* ctx);

UNIFIERRAM_API UnifierRamStatus unifierram_get_adapter_count(
    UnifierRamContext* ctx,
    uint32_t* out_count);

UNIFIERRAM_API UnifierRamStatus unifierram_get_adapter_info(
    UnifierRamContext* ctx,
    uint32_t adapter_index,
    UnifierRamAdapterInfo* out_info);

UNIFIERRAM_API UnifierRamStatus unifierram_evaluate_advisory(
    UnifierRamContext* ctx,
    uint32_t adapter_index,
    UnifierRamAdvisory* out_advisory);

UNIFIERRAM_API UnifierRamStatus unifierram_begin_owned_allocation(
    UnifierRamContext* ctx,
    uint64_t bytes);

UNIFIERRAM_API UnifierRamStatus unifierram_end_owned_allocation(
    UnifierRamContext* ctx,
    uint64_t bytes);

UNIFIERRAM_API UnifierRamStatus unifierram_get_active_managed_bytes(
    UnifierRamContext* ctx,
    uint64_t* out_bytes);

#ifdef __cplusplus
}
#endif
