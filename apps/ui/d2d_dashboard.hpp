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

/// Hardware-accelerated Direct2D + DirectWrite dashboard implementing the
/// Stitch "Fluent Precision Telemetry" Windows 11 Task Manager Performance layout.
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

    struct ChartSeries {
        const std::vector<double>* samples{nullptr};
        D2D1_COLOR_F strokeColor{};
        float fillAlpha{0.18f};
        bool dashed{false};
        float strokeWidth{2.0f};
    };

    struct CompositionSegment {
        std::wstring label;
        std::wstring valueText;
        std::wstring subText;
        double fraction{0.0};
        D2D1_COLOR_F color{};
    };

    struct StatRow {
        std::wstring key;
        std::wstring value;
        D2D1_COLOR_F valueColor{};
    };

    [[nodiscard]] bool EnsureDeviceResources();
    void DiscardDeviceResources() noexcept;

    void DrawTopBar(const UiRenderSnapshot& snap, float width);
    void DrawSidebarRail(const UiRenderSnapshot& snap, float height);
    void DrawFooterBar(const UiRenderSnapshot& snap, float width, float height);

    void DrawUnifiedMemoryView(
        const UiRenderSnapshot& snap,
        float x,
        float width,
        float startY,
        float& outBottom);

    void DrawSystemRamView(
        const UiRenderSnapshot& snap,
        float x,
        float width,
        float startY,
        float& outBottom);

    void DrawAdapterDetailView(
        const UiRenderSnapshot& snap,
        float x,
        float width,
        float startY,
        float& outBottom);

    void DrawBenchmarkView(
        const UiRenderSnapshot& snap,
        float x,
        float width,
        float startY,
        float& outBottom);

    void DrawPolicySafetyView(
        const UiRenderSnapshot& snap,
        float x,
        float width,
        float startY,
        float& outBottom);

    void DrawSectionHeader(
        const std::wstring& title,
        const std::wstring& tag,
        const std::wstring& subtitle,
        const std::wstring& badgeText,
        D2D1_COLOR_F badgeColor,
        const std::wstring& rightMeta,
        float x,
        float width,
        float y);

    void DrawTimeSeriesGraph(
        D2D1_RECT_F cardRect,
        const std::wstring& title,
        const std::wstring& subtitle,
        const std::wstring& rightHeader,
        const std::vector<ChartSeries>& seriesList,
        const std::vector<std::pair<std::wstring, D2D1_COLOR_F>>& legendItems);

    void DrawSparkline(
        D2D1_RECT_F rect,
        const std::vector<double>& primary,
        D2D1_COLOR_F primaryColor,
        const std::vector<double>* secondary = nullptr,
        D2D1_COLOR_F secondaryColor = D2D1_COLOR_F{});

    void DrawSeriesPath(
        D2D1_RECT_F plotRect,
        const std::vector<double>& samples,
        D2D1_COLOR_F strokeColor,
        float fillAlpha,
        bool dashed,
        float strokeWidth,
        bool drawEndpointDot);

    void DrawCompositionBar(
        D2D1_RECT_F cardRect,
        const std::wstring& title,
        const std::wstring& totalTag,
        const std::wstring& rightSummary,
        const std::vector<CompositionSegment>& segments);

    void DrawStatCard(
        D2D1_RECT_F cardRect,
        const std::wstring& title,
        const std::wstring& rightTag,
        D2D1_COLOR_F tagColor,
        const std::vector<StatRow>& rows);

    void DrawRoundedCard(
        D2D1_RECT_F rect,
        D2D1_COLOR_F fillColor,
        D2D1_COLOR_F borderColor,
        float radius = 8.0f,
        float strokeWidth = 1.0f);

    void DrawPillButton(
        const std::string& id,
        D2D1_RECT_F rect,
        const std::wstring& label,
        bool active,
        D2D1_COLOR_F accentColor,
        std::function<void()> onClick,
        bool clippedToBody = true);

    void DrawTextLine(
        const std::wstring& text,
        D2D1_RECT_F rect,
        IDWriteTextFormat* format,
        D2D1_COLOR_F color);

    HWND hwnd_{nullptr};
    UiController& controller_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> dashedStroke_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> dottedStroke_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> titleFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> headlineXlFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> headingFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bodyBoldFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bodyFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> captionFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> monoFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> monoRightFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> centerFormat_;

    std::vector<HitZone> hitZones_;
    std::string hoveredId_;
    float scrollY_{0.0f};
    float maxScrollY_{0.0f};
    float lastHeight_{800.0f};
};

}  // namespace unifierram::ui
