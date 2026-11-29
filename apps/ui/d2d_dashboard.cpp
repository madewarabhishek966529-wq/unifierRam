#include "apps/ui/d2d_dashboard.hpp"

#include "core/safety/com_utils.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace unifierram::ui {
namespace {

constexpr D2D1_COLOR_F ColorFromHex(std::uint32_t rgb, float alpha = 1.0f) noexcept {
    return D2D1_COLOR_F{
        static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(rgb & 0xFFu) / 255.0f,
        alpha};
}

constexpr D2D1_COLOR_F kBgCanvas = ColorFromHex(0x0D1117);
constexpr D2D1_COLOR_F kBgHeader = ColorFromHex(0x131821);
constexpr D2D1_COLOR_F kBgCard = ColorFromHex(0x171D28);
constexpr D2D1_COLOR_F kBgCardAlt = ColorFromHex(0x1C2330);
constexpr D2D1_COLOR_F kBorderDefault = ColorFromHex(0x283244);
constexpr D2D1_COLOR_F kBorderHover = ColorFromHex(0x475569);
constexpr D2D1_COLOR_F kAccentBlue = ColorFromHex(0x38BDF8);
constexpr D2D1_COLOR_F kAccentBlueFill = ColorFromHex(0x0EA5E9, 0.22f);
constexpr D2D1_COLOR_F kTextPrimary = ColorFromHex(0xF1F5F9);
constexpr D2D1_COLOR_F kTextSecondary = ColorFromHex(0x94A3B8);
constexpr D2D1_COLOR_F kTextMuted = ColorFromHex(0x64748B);
constexpr D2D1_COLOR_F kGreen = ColorFromHex(0x34D399);
constexpr D2D1_COLOR_F kAmber = ColorFromHex(0xFBBF24);
constexpr D2D1_COLOR_F kRed = ColorFromHex(0xFB7185);
constexpr D2D1_COLOR_F kBarTrack = ColorFromHex(0x232B3B);

[[nodiscard]] std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    (void)MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

[[nodiscard]] std::wstring FormatBytesW(std::uint64_t bytes) {
    return Utf8ToWide(safety::FormatBytes(bytes));
}

[[nodiscard]] std::wstring FormatMsW(double ms) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(3) << ms << L" ms";
    return oss.str();
}

[[nodiscard]] std::wstring FormatPercentW(double pct) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(1) << pct << L"%";
    return oss.str();
}

[[nodiscard]] D2D1_COLOR_F ColorForPressure(memory::PressureLevel level) noexcept {
    switch (level) {
        case memory::PressureLevel::Normal:
            return kGreen;
        case memory::PressureLevel::Warning:
            return kAmber;
        case memory::PressureLevel::Critical:
            return kRed;
        case memory::PressureLevel::Unknown:
        default:
            return kTextSecondary;
    }
}

[[nodiscard]] bool PointInRect(float x, float y, D2D1_RECT_F r) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

}  // namespace

D2dDashboard::D2dDashboard(HWND hwnd, UiController& controller)
    : hwnd_(hwnd), controller_(controller) {
    (void)D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf());
    (void)DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf()));

    if (dwriteFactory_) {
        auto makeFormat = [&](float size, DWRITE_FONT_WEIGHT weight, auto& out) {
            (void)dwriteFactory_->CreateTextFormat(
                L"Segoe UI",
                nullptr,
                weight,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                size,
                L"en-US",
                out.GetAddressOf());
        };
        makeFormat(20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, titleFormat_);
        makeFormat(15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, headingFormat_);
        makeFormat(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, bodyBoldFormat_);
        makeFormat(12.5f, DWRITE_FONT_WEIGHT_NORMAL, bodyFormat_);
        makeFormat(11.5f, DWRITE_FONT_WEIGHT_NORMAL, captionFormat_);
        makeFormat(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, centerFormat_);

        if (centerFormat_) {
            (void)centerFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            (void)centerFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        if (bodyFormat_) {
            (void)bodyFormat_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        }
        if (captionFormat_) {
            (void)captionFormat_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        }
    }
}

bool D2dDashboard::EnsureDeviceResources() {
    if (renderTarget_) {
        return true;
    }
    if (!d2dFactory_ || hwnd_ == nullptr) {
        return false;
    }

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const D2D1_SIZE_U size = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));

    const HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(hwnd_, size),
        renderTarget_.GetAddressOf());
    if (FAILED(hr) || !renderTarget_) {
        return false;
    }

    (void)renderTarget_->CreateSolidColorBrush(kTextPrimary, brush_.GetAddressOf());
    return static_cast<bool>(brush_);
}

void D2dDashboard::DiscardDeviceResources() noexcept {
    brush_.Reset();
    renderTarget_.Reset();
}

void D2dDashboard::Resize(UINT widthPx, UINT heightPx) {
    if (renderTarget_) {
        const HRESULT hr = renderTarget_->Resize(
            D2D1::SizeU(std::max<UINT>(1, widthPx), std::max<UINT>(1, heightPx)));
        if (FAILED(hr)) {
            DiscardDeviceResources();
        }
    }
}

bool D2dDashboard::HandleMouseMove(float dipX, float dipY) {
    const float bodyBottom = std::max(104.0f, lastHeight_ - 30.0f);
    std::string newHover;
    for (auto it = hitZones_.rbegin(); it != hitZones_.rend(); ++it) {
        if (!it->clickable) {
            continue;
        }
        if (it->clippedToBody && (dipY < 104.0f || dipY > bodyBottom)) {
            continue;
        }
        if (PointInRect(dipX, dipY, it->rect)) {
            newHover = it->id;
            break;
        }
    }
    if (newHover != hoveredId_) {
        hoveredId_ = std::move(newHover);
        return true;
    }
    return false;
}

bool D2dDashboard::HandleClick(float dipX, float dipY) {
    const float bodyBottom = std::max(104.0f, lastHeight_ - 30.0f);
    for (auto it = hitZones_.rbegin(); it != hitZones_.rend(); ++it) {
        if (!it->clickable) {
            continue;
        }
        if (it->clippedToBody && (dipY < 104.0f || dipY > bodyBottom)) {
            continue;
        }
        if (PointInRect(dipX, dipY, it->rect)) {
            if (it->action) {
                it->action();
            }
            return true;
        }
    }
    return false;
}

void D2dDashboard::HandleScroll(float wheelDeltaSteps) {
    scrollY_ = std::clamp(scrollY_ - wheelDeltaSteps * 44.0f, 0.0f, maxScrollY_);
}

void D2dDashboard::DrawRoundedCard(
    D2D1_RECT_F rect,
    D2D1_COLOR_F fillColor,
    D2D1_COLOR_F borderColor,
    float radius,
    float strokeWidth) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, radius, radius);
    brush_->SetColor(fillColor);
    renderTarget_->FillRoundedRectangle(rr, brush_.Get());
    brush_->SetColor(borderColor);
    renderTarget_->DrawRoundedRectangle(rr, brush_.Get(), strokeWidth);
}

void D2dDashboard::DrawTextLine(
    const std::wstring& text,
    D2D1_RECT_F rect,
    IDWriteTextFormat* format,
    D2D1_COLOR_F color) {
    if (format == nullptr || text.empty()) {
        return;
    }
    brush_->SetColor(color);
    renderTarget_->DrawTextW(
        text.c_str(),
        static_cast<UINT32>(text.size()),
        format,
        rect,
        brush_.Get(),
        D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void D2dDashboard::DrawPillButton(
    const std::string& id,
    D2D1_RECT_F rect,
    const std::wstring& label,
    bool active,
    D2D1_COLOR_F accentColor,
    std::function<void()> onClick,
    bool clippedToBody) {
    const bool hovered = (hoveredId_ == id);
    const D2D1_COLOR_F fill =
        active ? D2D1_COLOR_F{accentColor.r, accentColor.g, accentColor.b, 0.22f}
               : (hovered ? kBgCardAlt : kBgCard);
    const D2D1_COLOR_F border =
        active ? accentColor : (hovered ? kBorderHover : kBorderDefault);

    DrawRoundedCard(rect, fill, border, 7.0f, active ? 1.5f : 1.0f);
    DrawTextLine(label, rect, centerFormat_.Get(), active ? kTextPrimary : kTextSecondary);
    hitZones_.push_back(HitZone{id, rect, std::move(onClick), true, clippedToBody});
}

void D2dDashboard::DrawProgressBar(
    D2D1_RECT_F rect,
    double ratio,
    D2D1_COLOR_F fillColor) {
    const float h = rect.bottom - rect.top;
    const float radius = h * 0.5f;
    brush_->SetColor(kBarTrack);
    renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), brush_.Get());

    const double clamped = std::clamp(ratio, 0.0, 1.0);
    if (clamped > 0.005) {
        D2D1_RECT_F fillRect = rect;
        fillRect.right = rect.left + static_cast<float>((rect.right - rect.left) * clamped);
        brush_->SetColor(fillColor);
        renderTarget_->FillRoundedRectangle(
            D2D1::RoundedRect(fillRect, radius, radius), brush_.Get());
    }
}

void D2dDashboard::DrawHeaderAndNav(
    const UiRenderSnapshot& snap,
    float width,
    float& outContentTop) {
    const float headerHeight = 104.0f;
    brush_->SetColor(kBgHeader);
    renderTarget_->FillRectangle(D2D1::RectF(0, 0, width, headerHeight), brush_.Get());
    brush_->SetColor(kBorderDefault);
    renderTarget_->DrawLine(
        D2D1::Point2F(0, headerHeight), D2D1::Point2F(width, headerHeight), brush_.Get(), 1.0f);

    DrawTextLine(
        L"unifierRam",
        D2D1::RectF(24.0f, 14.0f, 260.0f, 42.0f),
        titleFormat_.Get(),
        kTextPrimary);

    std::wostringstream sub;
    sub << L"Unified Memory Intelligence (Windows 11 x64)  |  Seq #" << snap.sequenceId
        << L"  |  " << (snap.samplingInterval.count()) << L" ms  |  "
        << (snap.serviceConnected ? L"Service IPC" : L"Direct Core");
    DrawTextLine(
        sub.str(),
        D2D1::RectF(24.0f, 41.0f, width - 380.0f, 62.0f),
        captionFormat_.Get(),
        kTextSecondary);

    // Top-right profile pills + refresh button
    const char* profileNames[] = {"Balanced", "Gaming", "Productivity", "AI"};
    float rx = width - 24.0f;
    const float refreshW = 82.0f;
    DrawPillButton(
        "btn_refresh",
        D2D1::RectF(rx - refreshW, 18.0f, rx, 48.0f),
        L"Refresh",
        false,
        kAccentBlue,
        [this]() { controller_.TriggerImmediateRefresh(); },
        false);
    rx -= (refreshW + 10.0f);

    for (int idx = 3; idx >= 0; --idx) {
        const std::string name = profileNames[idx];
        const float pillW = (name == "Productivity") ? 102.0f : ((name == "AI") ? 48.0f : 78.0f);
        DrawPillButton(
            "prof_" + name,
            D2D1::RectF(rx - pillW, 18.0f, rx, 48.0f),
            Utf8ToWide(name),
            snap.activeProfileName == name,
            kAccentBlue,
            [this, name]() { controller_.SetActiveProfile(name); },
            false);
        rx -= (pillW + 8.0f);
    }

    // Navigation Tabs row
    struct TabItem {
        UiTab tab;
        const char* id;
        const wchar_t* label;
        float w;
    };
    const TabItem tabs[] = {
        {UiTab::Overview, "tab_overview", L"Overview & Telemetry", 170.0f},
        {UiTab::BenchmarkLab, "tab_bench", L"D3D12 Benchmark Lab", 175.0f},
        {UiTab::PolicyAndSafety, "tab_policy", L"Policy, Safety & IPC", 175.0f}};

    float tx = 24.0f;
    for (const auto& t : tabs) {
        DrawPillButton(
            t.id,
            D2D1::RectF(tx, 64.0f, tx + t.w, 94.0f),
            t.label,
            snap.activeTab == t.tab,
            kAccentBlue,
            [this, tab = t.tab]() {
                scrollY_ = 0.0f;
                controller_.SetActiveTab(tab);
            },
            false);
        tx += t.w + 10.0f;
    }

    outContentTop = headerHeight + 16.0f;
}

void D2dDashboard::DrawOverviewTab(
    const UiRenderSnapshot& snap,
    float width,
    float startY,
    float& outContentBottom) {
    const float pad = 24.0f;
    const float contentW = std::max(400.0f, width - pad * 2.0f);
    float y = startY;

    // 1. System Physical RAM & Commit Hero Card
    const float heroH = 126.0f;
    DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + heroH), kBgCard, kBorderDefault);

    DrawTextLine(
        L"Host System Memory & Collector Telemetry",
        D2D1::RectF(pad + 16.0f, y + 12.0f, pad + 420.0f, y + 34.0f),
        headingFormat_.Get(),
        kTextPrimary);

    const bool hostConstrained = snap.anySystemRamLow || snap.anySystemCommitLow;
    DrawRoundedCard(
        D2D1::RectF(pad + contentW - 246.0f, y + 12.0f, pad + contentW - 16.0f, y + 36.0f),
        hostConstrained ? ColorFromHex(0xEF4444, 0.16f) : ColorFromHex(0x10B981, 0.16f),
        hostConstrained ? kRed : kGreen,
        6.0f);
    DrawTextLine(
        hostConstrained ? L"HOST GUARD: LOW RAM / COMMIT" : L"HOST HEADROOM: HEALTHY",
        D2D1::RectF(pad + contentW - 246.0f, y + 12.0f, pad + contentW - 16.0f, y + 36.0f),
        centerFormat_.Get(),
        hostConstrained ? kRed : kGreen);

    const float colW = (contentW - 48.0f) * 0.5f;
    if (snap.systemMemory.valid) {
        const double ramRatio =
            1.0 - snap.systemMemory.AvailablePhysicalRatio().value_or(1.0);
        const std::wstring ramText =
            L"Physical RAM: " + FormatBytesW(snap.systemMemory.availablePhysicalBytes) +
            L" avail / " + FormatBytesW(snap.systemMemory.totalPhysicalBytes) +
            L" (" + std::to_wstring(snap.systemMemory.memoryLoadPercent) + L"% load)";
        DrawTextLine(
            ramText,
            D2D1::RectF(pad + 16.0f, y + 46.0f, pad + 16.0f + colW, y + 66.0f),
            bodyFormat_.Get(),
            kTextPrimary);
        DrawProgressBar(
            D2D1::RectF(pad + 16.0f, y + 70.0f, pad + 16.0f + colW, y + 80.0f),
            ramRatio,
            ramRatio >= 0.88 ? kRed : (ramRatio >= 0.78 ? kAmber : kAccentBlue));

        const double commitRatio =
            1.0 - snap.systemMemory.AvailableCommitRatio().value_or(1.0);
        const std::wstring commitText =
            L"System Commit: " + FormatBytesW(snap.systemMemory.availablePageFileBytes) +
            L" avail / " + FormatBytesW(snap.systemMemory.totalPageFileBytes);
        DrawTextLine(
            commitText,
            D2D1::RectF(pad + 32.0f + colW, y + 46.0f, pad + contentW - 16.0f, y + 66.0f),
            bodyFormat_.Get(),
            kTextPrimary);
        DrawProgressBar(
            D2D1::RectF(pad + 32.0f + colW, y + 70.0f, pad + contentW - 16.0f, y + 80.0f),
            commitRatio,
            commitRatio >= 0.90 ? kRed : kAccentBlue);
    } else {
        DrawTextLine(
            L"GlobalMemoryStatusEx unavailable",
            D2D1::RectF(pad + 16.0f, y + 48.0f, pad + contentW - 16.0f, y + 70.0f),
            bodyFormat_.Get(),
            kRed);
    }

    std::wostringstream pipeLine;
    pipeLine << L"Bounded Pipeline: " << snap.pipelineSize << L" / " << snap.pipelineCapacity
             << L" snapshots (evicted " << snap.droppedSamples << L")   |   "
             << L"DXGI Budget Watchers: " << snap.watchedAdapterEvents << L" adapters   |   "
             << L"Profile: " << Utf8ToWide(snap.activeProfileName);
    DrawTextLine(
        pipeLine.str(),
        D2D1::RectF(pad + 16.0f, y + 94.0f, pad + contentW - 16.0f, y + 116.0f),
        captionFormat_.Get(),
        kTextSecondary);

    y += heroH + 16.0f;

    // 2. Enumerated DXGI / D3D12 Adapter Cards
    DrawTextLine(
        L"Enumerated Display Adapters (D3D12 Architecture & DXGI Segment Budgets)",
        D2D1::RectF(pad, y, pad + contentW, y + 24.0f),
        headingFormat_.Get(),
        kTextPrimary);
    y += 30.0f;

    for (const auto& ad : snap.adapters) {
        const float cardH = 192.0f;
        const bool isSelected = (ad.sample.adapterIndex == snap.selectedAdapterIndex);
        const std::string cardId = "adapter_" + std::to_string(ad.sample.adapterIndex);
        const bool hovered = (hoveredId_ == cardId);
        const D2D1_COLOR_F border =
            isSelected ? kAccentBlue : (hovered ? kBorderHover : kBorderDefault);

        DrawRoundedCard(
            D2D1::RectF(pad, y, pad + contentW, y + cardH),
            isSelected ? kBgCardAlt : kBgCard,
            border,
            10.0f,
            isSelected ? 1.5f : 1.0f);
        hitZones_.push_back(HitZone{
            cardId,
            D2D1::RectF(pad, y, pad + contentW, y + cardH),
            [this, idx = ad.sample.adapterIndex]() { controller_.SelectAdapter(idx); },
            true});

        std::wostringstream titleSs;
        titleSs << L"Adapter [" << ad.sample.adapterIndex << L"]  "
                << Utf8ToWide(ad.sample.description)
                << L"   (" << Utf8ToWide(hardware::ToString(ad.sample.kind)) << L")";
        if (isSelected) {
            titleSs << L"  [Target]";
        }
        DrawTextLine(
            titleSs.str(),
            D2D1::RectF(pad + 16.0f, y + 12.0f, pad + contentW - 180.0f, y + 34.0f),
            bodyBoldFormat_.Get(),
            kTextPrimary);

        const D2D1_COLOR_F pColor = ColorForPressure(ad.pressure.level);
        DrawRoundedCard(
            D2D1::RectF(pad + contentW - 166.0f, y + 12.0f, pad + contentW - 16.0f, y + 34.0f),
            D2D1_COLOR_F{pColor.r, pColor.g, pColor.b, 0.16f},
            pColor,
            6.0f);
        DrawTextLine(
            L"Pressure: " + Utf8ToWide(memory::ToString(ad.pressure.level)),
            D2D1::RectF(pad + contentW - 166.0f, y + 12.0f, pad + contentW - 16.0f, y + 34.0f),
            centerFormat_.Get(),
            pColor);

        // Architecture & IDs row
        std::wostringstream archSs;
        archSs << L"D3D12: " << Utf8ToWide(hardware::ToString(ad.sample.d3d12Architecture.Classify()));
        if (ad.sample.d3d12Architecture.supported) {
            archSs << L"  [UMA=" << (ad.sample.d3d12Architecture.uma ? L"true" : L"false")
                   << L", Coherent=" << (ad.sample.d3d12Architecture.cacheCoherentUma ? L"true" : L"false")
                   << L", TBR=" << (ad.sample.d3d12Architecture.tileBasedRenderer ? L"true" : L"false")
                   << L", IsolatedMMU=" << (ad.sample.d3d12Architecture.isolatedMmu ? L"true" : L"false")
                   << L"]";
        }
        archSs << L"   |   Dedicated VRAM: " << FormatBytesW(ad.sample.dedicatedVideoMemoryBytes)
               << L"   |   Shared System: " << FormatBytesW(ad.sample.sharedSystemMemoryBytes);
        DrawTextLine(
            archSs.str(),
            D2D1::RectF(pad + 16.0f, y + 40.0f, pad + contentW - 16.0f, y + 60.0f),
            captionFormat_.Get(),
            kTextSecondary);

        // Local & Non-Local segment bars
        auto drawSegment = [&](const wchar_t* label, const hardware::SegmentBudgetInfo& seg, float sx, float sw) {
            if (!seg.supported) {
                DrawTextLine(
                    std::wstring(label) + L": Unsupported",
                    D2D1::RectF(sx, y + 68.0f, sx + sw, y + 88.0f),
                    bodyFormat_.Get(),
                    kTextMuted);
                DrawProgressBar(D2D1::RectF(sx, y + 92.0f, sx + sw, y + 100.0f), 0.0, kTextMuted);
                return;
            }
            const auto ratio = seg.UsageRatio();
            std::wostringstream segText;
            segText << label << L": " << FormatBytesW(seg.currentUsageBytes) << L" / "
                    << FormatBytesW(seg.budgetBytes);
            if (ratio.has_value()) {
                segText << L" [" << FormatPercentW(*ratio * 100.0) << L"]";
            }
            DrawTextLine(
                segText.str(),
                D2D1::RectF(sx, y + 68.0f, sx + sw, y + 88.0f),
                bodyFormat_.Get(),
                kTextPrimary);
            DrawProgressBar(
                D2D1::RectF(sx, y + 92.0f, sx + sw, y + 100.0f),
                ratio.value_or(0.0),
                ratio.value_or(0.0) >= 0.90 ? kRed : (ratio.value_or(0.0) >= 0.80 ? kAmber : kAccentBlue));
        };

        drawSegment(L"Local Segment", ad.sample.localSegment, pad + 16.0f, colW);
        drawSegment(L"Non-Local Segment", ad.sample.nonLocalSegment, pad + 32.0f + colW, colW);

        // Policy recommendation
        std::wostringstream recSs;
        recSs << L"Advisory Action: " << Utf8ToWide(memory::ToString(ad.recommendation.primaryAction))
              << L"   |   AllowSharedGrowth="
              << (ad.recommendation.allowSharedMemoryIncrease ? L"true" : L"false");
        DrawTextLine(
            recSs.str(),
            D2D1::RectF(pad + 16.0f, y + 114.0f, pad + contentW - 16.0f, y + 134.0f),
            bodyBoldFormat_.Get(),
            kAccentBlue);

        DrawTextLine(
            L"Reason: " + Utf8ToWide(ad.recommendation.reason),
            D2D1::RectF(pad + 16.0f, y + 138.0f, pad + contentW - 16.0f, y + 182.0f),
            captionFormat_.Get(),
            kTextSecondary);

        y += cardH + 12.0f;
    }

    outContentBottom = y;
}

void D2dDashboard::DrawBenchmarkTab(
    const UiRenderSnapshot& snap,
    float width,
    float startY,
    float& outContentBottom) {
    const float pad = 24.0f;
    const float contentW = std::max(400.0f, width - pad * 2.0f);
    float y = startY;

    // 1. Controls Card
    const float ctrlH = 148.0f;
    DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + ctrlH), kBgCard, kBorderDefault);
    DrawTextLine(
        L"Direct3D 12 Resource Placement & Reuse Benchmark",
        D2D1::RectF(pad + 16.0f, y + 12.0f, pad + 560.0f, y + 34.0f),
        headingFormat_.Get(),
        kTextPrimary);

    // Adapter selection pills
    DrawTextLine(
        L"Target Adapter:",
        D2D1::RectF(pad + 16.0f, y + 46.0f, pad + 130.0f, y + 72.0f),
        bodyFormat_.Get(),
        kTextSecondary);
    float ax = pad + 132.0f;
    for (const auto& ad : snap.adapters) {
        const float w = 185.0f;
        if (ax + w > pad + contentW - 16.0f) {
            break;
        }
        std::string label = "[" + std::to_string(ad.sample.adapterIndex) + "] " + ad.sample.description;
        if (label.size() > 23) {
            label = label.substr(0, 20) + "...";
        }
        DrawPillButton(
            "exp_ad_" + std::to_string(ad.sample.adapterIndex),
            D2D1::RectF(ax, y + 44.0f, ax + w, y + 72.0f),
            Utf8ToWide(label),
            snap.selectedAdapterIndex == ad.sample.adapterIndex,
            kAccentBlue,
            [this, idx = ad.sample.adapterIndex]() { controller_.SelectAdapter(idx); });
        ax += w + 8.0f;
    }

    // Iterations & Buffer size pills + Run button
    DrawTextLine(
        L"Iterations / Buffer:",
        D2D1::RectF(pad + 16.0f, y + 86.0f, pad + 132.0f, y + 114.0f),
        bodyFormat_.Get(),
        kTextSecondary);
    float bx = pad + 132.0f;
    for (std::uint32_t iters : {10u, 30u, 60u}) {
        DrawPillButton(
            "exp_iter_" + std::to_string(iters),
            D2D1::RectF(bx, y + 84.0f, bx + 62.0f, y + 112.0f),
            std::to_wstring(iters) + L"x",
            snap.expIterations == iters,
            kAccentBlue,
            [this, iters]() { controller_.SetExperimentIterations(iters); });
        bx += 68.0f;
    }
    bx += 12.0f;
    for (std::uint32_t kb : {256u, 512u, 2048u}) {
        const std::wstring lbl = (kb >= 1024u) ? (std::to_wstring(kb / 1024u) + L" MiB")
                                               : (std::to_wstring(kb) + L" KiB");
        DrawPillButton(
            "exp_kb_" + std::to_string(kb),
            D2D1::RectF(bx, y + 84.0f, bx + 78.0f, y + 112.0f),
            lbl,
            snap.expBufferSizeKb == kb,
            kAccentBlue,
            [this, kb]() { controller_.SetExperimentBufferKb(kb); });
        bx += 84.0f;
    }

    DrawPillButton(
        "btn_run_exp",
        D2D1::RectF(pad + contentW - 216.0f, y + 84.0f, pad + contentW - 16.0f, y + 114.0f),
        snap.experimentRunning ? L"Running on GPU..." : L"Run D3D12 Experiment",
        true,
        snap.experimentRunning ? kAmber : kGreen,
        [this]() { controller_.StartExperimentAsync(); });

    DrawTextLine(
        L"Status: " + Utf8ToWide(snap.experimentStatus),
        D2D1::RectF(pad + 16.0f, y + 120.0f, pad + contentW - 16.0f, y + 142.0f),
        captionFormat_.Get(),
        snap.experimentRunning ? kAmber : kTextSecondary);

    y += ctrlH + 14.0f;

    // 2. Latest Comparison Card
    if (snap.latestExperiment.has_value() && snap.latestExperiment->success) {
        const auto& comp = snap.latestExperiment->comparison;
        const float resH = 156.0f;
        DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + resH), kBgCard, kBorderDefault);

        DrawTextLine(
            L"Latest Comparison — " + Utf8ToWide(comp.adapterDescription) +
                L" [" + Utf8ToWide(hardware::ToString(comp.architecture.Classify())) + L"]",
            D2D1::RectF(pad + 16.0f, y + 12.0f, pad + contentW - 240.0f, y + 34.0f),
            bodyBoldFormat_.Get(),
            kTextPrimary);

        const D2D1_COLOR_F vCol =
            comp.regressionDetected ? kRed : (comp.avgLatencyDeltaPercent < -2.0 ? kGreen : kAccentBlue);
        DrawTextLine(
            Utf8ToWide(comp.verdict),
            D2D1::RectF(pad + contentW - 350.0f, y + 12.0f, pad + contentW - 16.0f, y + 34.0f),
            bodyBoldFormat_.Get(),
            vCol);

        const float halfW = (contentW - 48.0f) * 0.5f;
        auto drawRunBox = [&](const wchar_t* title, const optimization::RunStatistics& st, float x) {
            DrawRoundedCard(
                D2D1::RectF(x, y + 44.0f, x + halfW, y + 140.0f), kBgCardAlt, kBorderDefault, 8.0f);
            DrawTextLine(title, D2D1::RectF(x + 12.0f, y + 50.0f, x + halfW - 12.0f, y + 70.0f), bodyBoldFormat_.Get(), kAccentBlue);

            std::wostringstream s1;
            s1 << L"Avg: " << FormatMsW(st.avgMs) << L"   |   P95: " << FormatMsW(st.p95Ms)
               << L"   |   P99: " << FormatMsW(st.p99Ms);
            DrawTextLine(s1.str(), D2D1::RectF(x + 12.0f, y + 74.0f, x + halfW - 12.0f, y + 94.0f), bodyFormat_.Get(), kTextPrimary);

            std::wostringstream s2;
            s2 << std::fixed << std::setprecision(1)
               << L"Est FPS: " << st.estimatedAvgFps << L" (1% low: " << st.estimated1PercentLowFps
               << L")   |   Peak Local: " << FormatBytesW(st.peakLocalUsageBytes);
            DrawTextLine(s2.str(), D2D1::RectF(x + 12.0f, y + 98.0f, x + halfW - 12.0f, y + 132.0f), captionFormat_.Get(), kTextSecondary);
        };

        drawRunBox(L"Baseline (Committed Allocations)", comp.baseline, pad + 16.0f);
        drawRunBox(L"Optimized (Placed-Heap Reuse)", comp.optimized, pad + 32.0f + halfW);
        y += resH + 14.0f;
    }

    // 3. SQLite Benchmark History Card
    const float rowH = 26.0f;
    const float histH = 60.0f + static_cast<float>(std::max<std::size_t>(1, snap.history.size())) * rowH;
    DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + histH), kBgCard, kBorderDefault);
    DrawTextLine(
        L"Recorded Benchmark History (SQLite: " + Utf8ToWide(snap.dbPath) + L")",
        D2D1::RectF(pad + 16.0f, y + 12.0f, pad + contentW - 16.0f, y + 34.0f),
        headingFormat_.Get(),
        kTextPrimary);

    if (snap.history.empty()) {
        DrawTextLine(
            L"No benchmark runs recorded yet. Click 'Run D3D12 Experiment' above to record one.",
            D2D1::RectF(pad + 16.0f, y + 44.0f, pad + contentW - 16.0f, y + 68.0f),
            bodyFormat_.Get(),
            kTextSecondary);
    } else {
        float ry = y + 42.0f;
        for (const auto& rec : snap.history) {
            std::wostringstream row;
            row << L"#" << rec.id << L" [" << Utf8ToWide(rec.recordedAtUtc) << L"]  "
                << Utf8ToWide(rec.adapterDescription) << L" (" << Utf8ToWide(rec.profileName)
                << L")  |  base=" << FormatMsW(rec.baselineAvgMs)
                << L" -> opt=" << FormatMsW(rec.optimizedAvgMs)
                << L"  |  " << Utf8ToWide(rec.verdict);
            DrawTextLine(
                row.str(),
                D2D1::RectF(pad + 16.0f, ry, pad + contentW - 16.0f, ry + rowH),
                captionFormat_.Get(),
                rec.regressionDetected ? kRed : kTextSecondary);
            ry += rowH;
        }
    }

    outContentBottom = y + histH + 16.0f;
}

void D2dDashboard::DrawPolicySafetyTab(
    const UiRenderSnapshot& snap,
    float width,
    float startY,
    float& outContentBottom) {
    const float pad = 24.0f;
    const float contentW = std::max(400.0f, width - pad * 2.0f);
    float y = startY;

    // 1. Pressure Policy Card
    const float polH = 148.0f;
    DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + polH), kBgCard, kBorderDefault);
    DrawTextLine(
        L"Active Pressure Policy (" + Utf8ToWide(snap.activeProfileName) + L")",
        D2D1::RectF(pad + 16.0f, y + 12.0f, pad + contentW - 16.0f, y + 34.0f),
        headingFormat_.Get(),
        kTextPrimary);
    DrawTextLine(
        Utf8ToWide(snap.activeProfileDescription),
        D2D1::RectF(pad + 16.0f, y + 36.0f, pad + contentW - 16.0f, y + 58.0f),
        bodyFormat_.Get(),
        kTextSecondary);

    const auto& th = snap.activeThresholds;
    std::wostringstream thLine1;
    thLine1 << L"Warning: >= " << FormatPercentW(th.warningUsageRatio * 100.0)
            << L" for " << (th.warningDwellTime.count() / 1000) << L"s   |   "
            << L"Critical: >= " << FormatPercentW(th.criticalUsageRatio * 100.0)
            << L" for " << (th.criticalDwellTime.count() / 1000) << L"s   |   "
            << L"Clear Warning: < " << FormatPercentW(th.clearWarningUsageRatio * 100.0)
            << L" for " << (th.clearWarningDwellTime.count() / 1000) << L"s   |   "
            << L"Clear Critical: < " << FormatPercentW(th.clearCriticalUsageRatio * 100.0)
            << L" for " << (th.clearCriticalDwellTime.count() / 1000) << L"s";
    DrawTextLine(
        thLine1.str(),
        D2D1::RectF(pad + 16.0f, y + 66.0f, pad + contentW - 16.0f, y + 98.0f),
        bodyFormat_.Get(),
        kTextPrimary);

    std::wostringstream thLine2;
    thLine2 << L"Host Guards: Low Physical RAM <= " << FormatBytesW(th.criticalLowSystemRamAvailableBytes)
            << L" or <= " << FormatPercentW(th.criticalLowSystemRamAvailableRatio * 100.0)
            << L"   |   Low Commit <= " << FormatPercentW(th.criticalLowCommitAvailableRatio * 100.0)
            << L"   |   Max Telemetry Age: " << (th.maxTelemetryAge.count() / 1000) << L"s";
    DrawTextLine(
        thLine2.str(),
        D2D1::RectF(pad + 16.0f, y + 104.0f, pad + contentW - 16.0f, y + 136.0f),
        captionFormat_.Get(),
        kAccentBlue);

    y += polH + 14.0f;

    // 2. Safety Controller & Service IPC Card
    const float secH = 148.0f;
    DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + secH), kBgCard, kBorderDefault);
    DrawTextLine(
        L"Safety Controller & ACL-Hardened Service IPC",
        D2D1::RectF(pad + 16.0f, y + 12.0f, pad + contentW - 260.0f, y + 34.0f),
        headingFormat_.Get(),
        kTextPrimary);

    DrawPillButton(
        "btn_ping_svc",
        D2D1::RectF(pad + contentW - 250.0f, y + 12.0f, pad + contentW - 134.0f, y + 40.0f),
        L"Ping Service",
        false,
        kAccentBlue,
        [this]() { controller_.PingServiceAsync(); });

    DrawPillButton(
        "btn_reset_fb",
        D2D1::RectF(pad + contentW - 126.0f, y + 12.0f, pad + contentW - 16.0f, y + 40.0f),
        L"Clear Fallback",
        snap.safetyInFallback,
        kAmber,
        [this]() { controller_.ResetSafetyFallback(); });

    std::wostringstream scLine;
    scLine << L"Ceilings: Max Single Alloc " << FormatBytesW(snap.activeSafetyConfig.maxSingleAllocationBytes)
           << L"   |   Max Total Managed " << FormatBytesW(snap.activeSafetyConfig.maxTotalManagedBytes)
           << L"   |   Active Managed: " << FormatBytesW(snap.activeManagedBytes)
           << L"   |   Fence Timeout: " << snap.activeSafetyConfig.fenceWaitTimeout.count() << L" ms";
    DrawTextLine(
        scLine.str(),
        D2D1::RectF(pad + 16.0f, y + 48.0f, pad + contentW - 16.0f, y + 76.0f),
        bodyFormat_.Get(),
        kTextPrimary);

    DrawTextLine(
        L"Service Host (\\\\.\\pipe\\unifierRam_telemetry_v1): " + Utf8ToWide(snap.serviceStatus),
        D2D1::RectF(pad + 16.0f, y + 80.0f, pad + contentW - 16.0f, y + 102.0f),
        bodyFormat_.Get(),
        snap.serviceConnected ? kGreen : kTextSecondary);

    DrawTextLine(
        L"IPC Security: Protected DACL (User + SYSTEM + AppContainer)  |  PIPE_REJECT_REMOTE_CLIENTS  |  "
        L"Caller SID Auth  |  16 KiB Cap  |  Allowlist {Ping, GetSnapshot, GetProfile, SetProfile}",
        D2D1::RectF(pad + 16.0f, y + 106.0f, pad + contentW - 16.0f, y + 138.0f),
        captionFormat_.Get(),
        kTextMuted);

    y += secH + 14.0f;

    // 3. Guarantees & Non-Goals Card
    const float nonH = 122.0f;
    DrawRoundedCard(D2D1::RectF(pad, y, pad + contentW, y + nonH), kBgCard, kBorderDefault);
    DrawTextLine(
        L"Project Boundaries, SDK & Reliability Guarantees",
        D2D1::RectF(pad + 16.0f, y + 12.0f, pad + contentW - 16.0f, y + 34.0f),
        headingFormat_.Get(),
        kTextPrimary);
    DrawTextLine(
        L"• Does NOT convert system RAM into physical VRAM, hijack third-party allocations, or modify WDDM/BIOS/registry/page-files.\n"
        L"• UMA & CacheCoherentUMA are queried strictly from D3D12_FEATURE_DATA_ARCHITECTURE1/ARCHITECTURE (never guessed from vendor name).\n"
        L"• Compatible applications integrate opt-in via unifierRam_sdk.dll (C ABI v1) with safe no-op fallbacks and RAII COM lifetimes.",
        D2D1::RectF(pad + 16.0f, y + 40.0f, pad + contentW - 16.0f, y + 114.0f),
        bodyFormat_.Get(),
        kTextSecondary);

    outContentBottom = y + nonH + 16.0f;
}

void D2dDashboard::DrawFooterBar(const UiRenderSnapshot& snap, float width, float height) {
    const float footerH = 30.0f;
    const float top = height - footerH;
    brush_->SetColor(kBgHeader);
    renderTarget_->FillRectangle(D2D1::RectF(0, top, width, height), brush_.Get());
    brush_->SetColor(kBorderDefault);
    renderTarget_->DrawLine(D2D1::Point2F(0, top), D2D1::Point2F(width, top), brush_.Get(), 1.0f);

    DrawTextLine(
        Utf8ToWide(snap.statusBanner),
        D2D1::RectF(24.0f, top + 5.0f, width - 220.0f, height - 3.0f),
        captionFormat_.Get(),
        kTextSecondary);

    DrawTextLine(
        L"unifierRam v0.1.0  |  Scroll wheel supported",
        D2D1::RectF(width - 240.0f, top + 5.0f, width - 16.0f, height - 3.0f),
        captionFormat_.Get(),
        kTextMuted);
}

void D2dDashboard::Render() {
    if (!EnsureDeviceResources()) {
        return;
    }

    const UiRenderSnapshot snap = controller_.Snapshot();
    hitZones_.clear();

    const D2D1_SIZE_F size = renderTarget_->GetSize();
    const float width = size.width;
    const float height = size.height;
    lastHeight_ = height;
    const float footerTop = height - 30.0f;

    renderTarget_->BeginDraw();
    renderTarget_->Clear(kBgCanvas);

    // Draw scrollable tab body clipped between header and footer first, then overlay header/footer.
    const float headerBottom = 120.0f;
    renderTarget_->PushAxisAlignedClip(
        D2D1::RectF(0.0f, 104.0f, width, footerTop), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float contentBottom = headerBottom;
    const float scrolledStart = headerBottom - scrollY_;
    switch (snap.activeTab) {
        case UiTab::BenchmarkLab:
            DrawBenchmarkTab(snap, width, scrolledStart, contentBottom);
            break;
        case UiTab::PolicyAndSafety:
            DrawPolicySafetyTab(snap, width, scrolledStart, contentBottom);
            break;
        case UiTab::Overview:
        default:
            DrawOverviewTab(snap, width, scrolledStart, contentBottom);
            break;
    }

    renderTarget_->PopAxisAlignedClip();

    const float totalContentH = (contentBottom + scrollY_) - headerBottom;
    const float visibleH = std::max(1.0f, footerTop - headerBottom);
    maxScrollY_ = std::max(0.0f, totalContentH - visibleH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);

    // Draw fixed header & footer last so their hit zones match top z-order.
    float unusedContentTop = 0.0f;
    DrawHeaderAndNav(snap, width, unusedContentTop);
    DrawFooterBar(snap, width, height);

    const HRESULT hr = renderTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
    }
}

}  // namespace unifierram::ui
