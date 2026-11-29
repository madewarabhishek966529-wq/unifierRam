#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include "apps/ui/ui_state.hpp"

#include <functional>
#include <string>
#include <vector>

namespace unifierram::ui {

/// Hardware-accelerated Direct2D + DirectWrite desktop dashboard renderer.
class D2dDashboard {
public:
    D2dDashboard(HWND hwnd, UiController& controller);
    ~D2dDashboard() = default;

    D2dDashboard(const D2dDashboard&) = delete;
    D2dDashboard& operator=(const D2dDashboard&) = delete;

    void Resize(UINT widthPx, UINT heightPx);
    void Render();

    [[nodiscard]] bool HandleMouseMove(float dipX, float dipY);
    [[nodiscard]] bool HandleClick(float dipX, float dipY);
    void HandleScroll(float wheelDeltaSteps);

private:
    struct HitZone {
        std::string id;
        D2D1_RECT_F rect{};
        std::function<void()> action;
        bool clickable{true};
        bool clippedToBody{true};
    };

    [[nodiscard]] bool EnsureDeviceResources();
    void DiscardDeviceResources() noexcept;

    void DrawHeaderAndNav(
        const UiRenderSnapshot& snap,
        float width,
        float& outContentTop);

    void DrawOverviewTab(
        const UiRenderSnapshot& snap,
        float width,
        float startY,
        float& outContentBottom);

    void DrawBenchmarkTab(
        const UiRenderSnapshot& snap,
        float width,
        float startY,
        float& outContentBottom);

    void DrawPolicySafetyTab(
        const UiRenderSnapshot& snap,
        float width,
        float startY,
        float& outContentBottom);

    void DrawFooterBar(const UiRenderSnapshot& snap, float width, float height);

    void DrawRoundedCard(
        D2D1_RECT_F rect,
        D2D1_COLOR_F fillColor,
        D2D1_COLOR_F borderColor,
        float radius = 10.0f,
        float strokeWidth = 1.0f);

    void DrawPillButton(
        const std::string& id,
        D2D1_RECT_F rect,
        const std::wstring& label,
        bool active,
        D2D1_COLOR_F accentColor,
        std::function<void()> onClick,
        bool clippedToBody = true);

    void DrawProgressBar(
        D2D1_RECT_F rect,
        double ratio,
        D2D1_COLOR_F fillColor);

    void DrawTextLine(
        const std::wstring& text,
        D2D1_RECT_F rect,
        IDWriteTextFormat* format,
        D2D1_COLOR_F color);

    HWND hwnd_{nullptr};
    UiController& controller_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> titleFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> headingFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bodyBoldFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bodyFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> captionFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> centerFormat_;

    std::vector<HitZone> hitZones_;
    std::string hoveredId_;
    float scrollY_{0.0f};
    float maxScrollY_{0.0f};
    float lastHeight_{800.0f};
};

}  // namespace unifierram::ui
