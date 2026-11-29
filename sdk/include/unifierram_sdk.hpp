#pragma once

#include "unifierram_sdk.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace unifierram::sdk {

/// Thin RAII C++20 wrapper over the opt-in unifierRam C SDK.
class Client {
public:
    explicit Client(const char* profileName = "Balanced") {
        (void)unifierram_create(UNIFIERRAM_SDK_API_VERSION, profileName, &ctx_);
    }

    ~Client() { Reset(); }

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    Client(Client&& other) noexcept : ctx_(other.ctx_) { other.ctx_ = nullptr; }
    Client& operator=(Client&& other) noexcept {
        if (this != &other) {
            Reset();
            ctx_ = other.ctx_;
            other.ctx_ = nullptr;
        }
        return *this;
    }

    void Reset() noexcept {
        if (ctx_ != nullptr) {
            unifierram_destroy(ctx_);
            ctx_ = nullptr;
        }
    }

    [[nodiscard]] bool IsValid() const noexcept { return ctx_ != nullptr; }

    [[nodiscard]] std::vector<UnifierRamAdapterInfo> EnumerateAdapters() const {
        std::vector<UnifierRamAdapterInfo> adapters;
        if (ctx_ == nullptr) {
            return adapters;
        }
        std::uint32_t count = 0;
        if (unifierram_get_adapter_count(ctx_, &count) != UNIFIERRAM_STATUS_OK) {
            return adapters;
        }
        adapters.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            UnifierRamAdapterInfo info{};
            if (unifierram_get_adapter_info(ctx_, i, &info) == UNIFIERRAM_STATUS_OK) {
                adapters.push_back(info);
            }
        }
        return adapters;
    }

    [[nodiscard]] std::optional<UnifierRamAdvisory> EvaluateAdvisory(
        std::uint32_t adapterIndex) const {
        if (ctx_ == nullptr) {
            return std::nullopt;
        }
        UnifierRamAdvisory advisory{};
        if (unifierram_evaluate_advisory(ctx_, adapterIndex, &advisory) != UNIFIERRAM_STATUS_OK) {
            return std::nullopt;
        }
        return advisory;
    }

    [[nodiscard]] UnifierRamStatus BeginOwnedAllocation(std::uint64_t bytes) const noexcept {
        return unifierram_begin_owned_allocation(ctx_, bytes);
    }

    [[nodiscard]] UnifierRamStatus EndOwnedAllocation(std::uint64_t bytes) const noexcept {
        return unifierram_end_owned_allocation(ctx_, bytes);
    }

    [[nodiscard]] std::uint64_t ActiveManagedBytes() const noexcept {
        std::uint64_t bytes = 0;
        (void)unifierram_get_active_managed_bytes(ctx_, &bytes);
        return bytes;
    }

private:
    UnifierRamContext* ctx_{nullptr};
};

}  // namespace unifierram::sdk
