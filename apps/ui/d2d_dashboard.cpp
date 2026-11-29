#include "apps/ui/d2d_dashboard.hpp"

#include "core/safety/com_utils.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace unifierram::ui {
namespace {

constexpr float kTopBarHeight = 52.0f;
constexpr float kSidebarWidth = 276.0f;
constexpr float kFooterHeight = 28.0f;

constexpr D2D1_COLOR_F ColorFromHex(std::uint32_t rgb, float alpha = 1.0f) noexcept {
    return D2D1_COLOR_F{
        static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(rgb & 0xFFu) / 255.0f,
        alpha};
}

// Stitch "Fluent Precision Telemetry" Dark Surface & Accent Tokens
constexpr D2D1_COLOR_F kBgCanvas = ColorFromHex(0x0F1218);
constexpr D2D1_COLOR_F kBgLowest = ColorFromHex(0x0B0E14);
constexpr D2D1_COLOR_F kBgRail = ColorFromHex(0x131720);
constexpr D2D1_COLOR_F kBgCard = ColorFromHex(0x161B24);
constexpr D2D1_COLOR_F kBgCardHigh = ColorFromHex(0x1D2330);
constexpr D2D1_COLOR_F kBorderDefault = ColorFromHex(0x262F3F);
constexpr D2D1_COLOR_F kBorderSubtle = ColorFromHex(0x1C2330);
constexpr D2D1_COLOR_F kBorderHover = ColorFromHex(0x475569);

constexpr D2D1_COLOR_F kPrimaryCyan = ColorFromHex(0x38BDF8);
constexpr D2D1_COLOR_F kPrimaryLight = ColorFromHex(0x8ED5FF);
constexpr D2D1_COLOR_F kSecondaryViolet = ColorFromHex(0xCEBDFF);
constexpr D2D1_COLOR_F kTertiaryEmerald = ColorFromHex(0x4EE6AA);
constexpr D2D1_COLOR_F kAmber = ColorFromHex(0xFBBF24);
constexpr D2D1_COLOR_F kRed = ColorFromHex(0xF87171);

constexpr D2D1_COLOR_F kTextPrimary = ColorFromHex(0xE1E2EB);
constexpr D2D1_COLOR_F kTextSecondary = ColorFromHex(0xBDC8D1);
constexpr D2D1_COLOR_F kTextMuted = ColorFromHex(0x87929A);
constexpr D2D1_COLOR_F kSlateSegment = ColorFromHex(0x32353B);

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

[[nodiscard]] std::wstring FormatBytesShortW(std::uint64_t bytes) {
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * kKiB;
    constexpr double kGiB = 1024.0 * kMiB;
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(2);
    if (bytes >= static_cast<std::uint64_t>(kGiB)) {
        oss << (static_cast<double>(bytes) / kGiB) << L" GiB";
    } else if (bytes >= static_cast<std::uint64_t>(kMiB)) {
        oss << (static_cast<double>(bytes) / kMiB) << L" MiB";
    } else if (bytes >= static_cast<std::uint64_t>(kKiB)) {
        oss << (static_cast<double>(bytes) / kKiB) << L" KiB";
    } else {
        oss << bytes << L" B";
    }
    return oss.str();
}

[[nodiscard]] std::wstring FormatMsW(double ms) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(3) << ms << L" ms";
    return oss.str();
}

[[nodiscard]] std::wstring FormatPercentW(double pct, int decimals = 1) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(decimals) << pct << L"%";
    return oss.str();
}

[[nodiscard]] std::wstring ShortAdapterNameW(std::string_view name) {
    std::string s(name);
    auto eraseSubstr = [&](std::string_view sub) {
        const auto pos = s.find(sub);
        if (pos != std::string::npos) {
            s.erase(pos, sub.size());
        }
    };
    eraseSubstr("(R)");
    eraseSubstr("(TM)");
    if (s.size() > 26) {
        s = s.substr(0, 23) + "...";
    }
    return Utf8ToWide(s);
}

[[nodiscard]] D2D1_COLOR_F ColorForPressure(memory::PressureLevel level) noexcept {
    switch (level) {
        case memory::PressureLevel::Normal:
            return kTertiaryEmerald;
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

    if (d2dFactory_) {
        const D2D1_STROKE_STYLE_PROPERTIES dashedProps = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_FLAT,
            D2D1_CAP_STYLE_FLAT,
            D2D1_CAP_STYLE_FLAT,
            D2D1_LINE_JOIN_MITER,
            10.0f,
            D2D1_DASH_STYLE_DASH,
            0.0f);
        (void)d2dFactory_->CreateStrokeStyle(&dashedProps, nullptr, 0, dashedStroke_.GetAddressOf());

        const D2D1_STROKE_STYLE_PROPERTIES dottedProps = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND,
            10.0f,
            D2D1_DASH_STYLE_DOT,
            0.0f);
        (void)d2dFactory_->CreateStrokeStyle(&dottedProps, nullptr, 0, dottedStroke_.GetAddressOf());
    }

    if (dwriteFactory_) {
        auto makeFormat = [&](const wchar_t* fontName, float size, DWRITE_FONT_WEIGHT weight, auto& out) {
            (void)dwriteFactory_->CreateTextFormat(
                fontName,
                nullptr,
                weight,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                size,
                L"en-US",
                out.GetAddressOf());
        };
        makeFormat(L"Segoe UI", 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, titleFormat_);
        makeFormat(L"Segoe UI", 24.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, headlineXlFormat_);
        makeFormat(L"Segoe UI", 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, headingFormat_);
        makeFormat(L"Segoe UI", 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, bodyBoldFormat_);
        makeFormat(L"Segoe UI", 12.0f, DWRITE_FONT_WEIGHT_NORMAL, bodyFormat_);
        makeFormat(L"Segoe UI", 11.0f, DWRITE_FONT_WEIGHT_NORMAL, captionFormat_);
        makeFormat(L"Consolas", 12.0f, DWRITE_FONT_WEIGHT_NORMAL, monoFormat_);
        makeFormat(L"Consolas", 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, monoRightFormat_);
        makeFormat(L"Segoe UI", 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, centerFormat_);

        if (monoRightFormat_) {
            (void)monoRightFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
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
    const float bodyBottom = std::max(kTopBarHeight, lastHeight_ - kFooterHeight);
    std::string newHover;
    for (auto it = hitZones_.rbegin(); it != hitZones_.rend(); ++it) {
        if (!it->clickable) {
            continue;
        }
        if (it->clippedToBody && (dipY < kTopBarHeight || dipY > bodyBottom)) {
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
    const float bodyBottom = std::max(kTopBarHeight, lastHeight_ - kFooterHeight);
    for (auto it = hitZones_.rbegin(); it != hitZones_.rend(); ++it) {
        if (!it->clickable) {
            continue;
        }
        if (it->clippedToBody && (dipY < kTopBarHeight || dipY > bodyBottom)) {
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
               : (hovered ? kBgCardHigh : kBgCard);
    const D2D1_COLOR_F border =
        active ? accentColor : (hovered ? kBorderHover : kBorderDefault);

    DrawRoundedCard(rect, fill, border, 5.0f, active ? 1.4f : 1.0f);
    DrawTextLine(label, rect, centerFormat_.Get(), active ? kTextPrimary : kTextSecondary);
    hitZones_.push_back(HitZone{id, rect, std::move(onClick), true, clippedToBody});
}

void D2dDashboard::DrawSeriesPath(
    D2D1_RECT_F plotRect,
    const std::vector<double>& samples,
    D2D1_COLOR_F strokeColor,
    float fillAlpha,
    bool dashed,
    float strokeWidth,
    bool drawEndpointDot) {
    if (!d2dFactory_ || samples.empty()) {
        return;
    }

    const float w = std::max(1.0f, plotRect.right - plotRect.left);
    const float h = std::max(1.0f, plotRect.bottom - plotRect.top);
    constexpr std::size_t kSlots = kUiHistorySamples;
    const std::size_t count = std::min(samples.size(), kSlots);

    auto pointAt = [&](std::size_t idx) -> D2D1_POINT_2F {
        const std::size_t slotOffset = (kSlots > count) ? (kSlots - count) : 0;
        const float xNorm =
            (kSlots > 1)
                ? static_cast<float>(slotOffset + idx) / static_cast<float>(kSlots - 1)
                : 1.0f;
        const double val = std::clamp(samples[samples.size() - count + idx], 0.0, 100.0);
        const float yNorm = static_cast<float>(val / 100.0);
        return D2D1::Point2F(
            plotRect.left + xNorm * w,
            plotRect.bottom - yNorm * (h - 4.0f) - 2.0f);
    };

    std::vector<D2D1_POINT_2F> pts;
    pts.reserve(count + 1);
    if (count == 1) {
        const D2D1_POINT_2F p = pointAt(0);
        pts.push_back(D2D1::Point2F(plotRect.left, p.y));
        pts.push_back(p);
    } else {
        for (std::size_t i = 0; i < count; ++i) {
            pts.push_back(pointAt(i));
        }
    }

    if (fillAlpha > 0.001f && pts.size() >= 2) {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> areaGeom;
        if (SUCCEEDED(d2dFactory_->CreatePathGeometry(areaGeom.GetAddressOf()))) {
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(areaGeom->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(
                    D2D1::Point2F(pts.front().x, plotRect.bottom), D2D1_FIGURE_BEGIN_FILLED);
                for (const auto& pt : pts) {
                    sink->AddLine(pt);
                }
                sink->AddLine(D2D1::Point2F(pts.back().x, plotRect.bottom));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close())) {
                    brush_->SetColor(D2D1_COLOR_F{strokeColor.r, strokeColor.g, strokeColor.b, fillAlpha});
                    renderTarget_->FillGeometry(areaGeom.Get(), brush_.Get());
                }
            }
        }
    }

    if (pts.size() >= 2) {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> lineGeom;
        if (SUCCEEDED(d2dFactory_->CreatePathGeometry(lineGeom.GetAddressOf()))) {
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(lineGeom->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(pts.front(), D2D1_FIGURE_BEGIN_HOLLOW);
                for (std::size_t i = 1; i < pts.size(); ++i) {
                    sink->AddLine(pts[i]);
                }
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                if (SUCCEEDED(sink->Close())) {
                    brush_->SetColor(strokeColor);
                    renderTarget_->DrawGeometry(
                        lineGeom.Get(),
                        brush_.Get(),
                        strokeWidth,
                        dashed ? dashedStroke_.Get() : nullptr);
                }
            }
        }
    }

    if (drawEndpointDot && !pts.empty()) {
        const D2D1_POINT_2F tip = pts.back();
        brush_->SetColor(D2D1_COLOR_F{strokeColor.r, strokeColor.g, strokeColor.b, 0.30f});
        renderTarget_->FillEllipse(D2D1::Ellipse(tip, 6.0f, 6.0f), brush_.Get());
        brush_->SetColor(strokeColor);
        renderTarget_->FillEllipse(D2D1::Ellipse(tip, 3.0f, 3.0f), brush_.Get());
    }
}

void D2dDashboard::DrawSparkline(
    D2D1_RECT_F rect,
    const std::vector<double>& primary,
    D2D1_COLOR_F primaryColor,
    const std::vector<double>* secondary,
    D2D1_COLOR_F secondaryColor) {
    DrawRoundedCard(rect, kBgLowest, kBorderSubtle, 4.0f, 1.0f);
    const float h = rect.bottom - rect.top;
    brush_->SetColor(kBorderSubtle);
    renderTarget_->DrawLine(
        D2D1::Point2F(rect.left + 2.0f, rect.top + h * 0.5f),
        D2D1::Point2F(rect.right - 2.0f, rect.top + h * 0.5f),
        brush_.Get(),
        1.0f,
        dottedStroke_.Get());

    const D2D1_RECT_F inner{rect.left + 2.0f, rect.top + 2.0f, rect.right - 2.0f, rect.bottom - 2.0f};
    if (secondary != nullptr && !secondary->empty()) {
        DrawSeriesPath(inner, *secondary, secondaryColor, 0.14f, true, 1.2f, false);
    }
    if (!primary.empty()) {
        DrawSeriesPath(inner, primary, primaryColor, 0.22f, false, 1.5f, false);
    }
}

void D2dDashboard::DrawTimeSeriesGraph(
    D2D1_RECT_F cardRect,
    const std::wstring& title,
    const std::wstring& subtitle,
    const std::wstring& rightHeader,
    const std::vector<ChartSeries>& seriesList,
    const std::vector<std::pair<std::wstring, D2D1_COLOR_F>>& legendItems) {
    DrawRoundedCard(cardRect, kBgCard, kBorderDefault, 8.0f, 1.0f);

    DrawTextLine(
        title + L"  " + subtitle,
        D2D1::RectF(cardRect.left + 16.0f, cardRect.top + 10.0f, cardRect.right - 200.0f, cardRect.top + 30.0f),
        bodyBoldFormat_.Get(),
        kTextPrimary);

    DrawTextLine(
        rightHeader,
        D2D1::RectF(cardRect.right - 220.0f, cardRect.top + 10.0f, cardRect.right - 16.0f, cardRect.top + 30.0f),
        monoRightFormat_.Get(),
        kPrimaryLight);

    const D2D1_RECT_F plot{
        cardRect.left + 16.0f,
        cardRect.top + 36.0f,
        cardRect.right - 16.0f,
        cardRect.bottom - 38.0f};
    DrawRoundedCard(plot, kBgLowest, kBorderDefault, 6.0f, 1.0f);

    // Task Manager dotted horizontal (25%, 50%, 75%) & vertical (15s, 30s, 45s) gridlines
    const float pw = plot.right - plot.left;
    const float ph = plot.bottom - plot.top;
    brush_->SetColor(kBorderDefault);
    for (int row = 1; row <= 3; ++row) {
        const float gy = plot.top + (ph * static_cast<float>(row) / 4.0f);
        renderTarget_->DrawLine(
            D2D1::Point2F(plot.left + 1.0f, gy),
            D2D1::Point2F(plot.right - 1.0f, gy),
            brush_.Get(),
            1.0f,
            dottedStroke_.Get());
    }
    for (int col = 1; col <= 3; ++col) {
        const float gx = plot.left + (pw * static_cast<float>(col) / 4.0f);
        renderTarget_->DrawLine(
            D2D1::Point2F(gx, plot.top + 1.0f),
            D2D1::Point2F(gx, plot.bottom - 1.0f),
            brush_.Get(),
            1.0f,
            dottedStroke_.Get());
    }

    DrawTextLine(L"100%", D2D1::RectF(plot.left + 8.0f, plot.top + 4.0f, plot.left + 60.0f, plot.top + 20.0f), monoFormat_.Get(), kTextMuted);
    DrawTextLine(L"0%", D2D1::RectF(plot.left + 8.0f, plot.bottom - 20.0f, plot.left + 60.0f, plot.bottom - 4.0f), monoFormat_.Get(), kTextMuted);

    for (const auto& s : seriesList) {
        if (s.samples != nullptr && !s.samples->empty()) {
            DrawSeriesPath(plot, *s.samples, s.strokeColor, s.fillAlpha, s.dashed, s.strokeWidth, true);
        }
    }

    // Bottom legend + 60s -> 0s (Live) markers
    float lx = cardRect.left + 16.0f;
    const float ly = cardRect.bottom - 28.0f;
    for (const auto& item : legendItems) {
        brush_->SetColor(item.second);
        renderTarget_->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(lx, ly + 4.0f, lx + 10.0f, ly + 14.0f), 2.0f, 2.0f),
            brush_.Get());
        lx += 16.0f;
        const float itemW = std::min(250.0f, static_cast<float>(item.first.size()) * 6.8f + 16.0f);
        DrawTextLine(item.first, D2D1::RectF(lx, ly + 1.0f, lx + itemW, ly + 20.0f), captionFormat_.Get(), kTextSecondary);
        lx += itemW + 8.0f;
    }

    DrawTextLine(
        L"60s      45s      30s      15s      0s (Live)",
        D2D1::RectF(cardRect.right - 290.0f, ly + 1.0f, cardRect.right - 16.0f, ly + 20.0f),
        monoRightFormat_.Get(),
        kTextMuted);
}

void D2dDashboard::DrawCompositionBar(
    D2D1_RECT_F cardRect,
    const std::wstring& title,
    const std::wstring& totalTag,
    const std::wstring& rightSummary,
    const std::vector<CompositionSegment>& segments) {
    DrawRoundedCard(cardRect, kBgCard, kBorderDefault, 8.0f, 1.0f);

    DrawTextLine(
        title + L"   " + totalTag,
        D2D1::RectF(cardRect.left + 16.0f, cardRect.top + 10.0f, cardRect.right - 230.0f, cardRect.top + 32.0f),
        bodyBoldFormat_.Get(),
        kTextPrimary);

    DrawTextLine(
        rightSummary,
        D2D1::RectF(cardRect.right - 250.0f, cardRect.top + 10.0f, cardRect.right - 16.0f, cardRect.top + 32.0f),
        monoRightFormat_.Get(),
        kPrimaryLight);

    const D2D1_RECT_F track{
        cardRect.left + 16.0f, cardRect.top + 38.0f, cardRect.right - 16.0f, cardRect.top + 62.0f};
    DrawRoundedCard(track, kBgLowest, kBorderDefault, 5.0f, 1.0f);

    const float innerW = std::max(1.0f, (track.right - track.left) - 4.0f);
    float curX = track.left + 2.0f;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const double frac = std::clamp(segments[i].fraction, 0.0, 1.0);
        if (frac <= 0.0) {
            continue;
        }
        float segW = static_cast<float>(innerW * frac);
        if (i + 1 == segments.size() || curX + segW > track.right - 2.0f) {
            segW = std::max(0.0f, (track.right - 2.0f) - curX);
        }
        if (segW >= 2.0f) {
            brush_->SetColor(segments[i].color);
            renderTarget_->FillRoundedRectangle(
                D2D1::RoundedRect(
                    D2D1::RectF(curX, track.top + 2.0f, curX + segW - 1.5f, track.bottom - 2.0f),
                    3.0f,
                    3.0f),
                brush_.Get());
            curX += segW;
        }
    }

    // 4-column micro breakdown tiles below the bar
    if (!segments.empty()) {
        const float cols = static_cast<float>(segments.size());
        const float gap = 10.0f;
        const float boxW = (innerW - gap * (cols - 1.0f)) / cols;
        float bx = track.left;
        const float by = track.bottom + 10.0f;
        for (const auto& seg : segments) {
            DrawRoundedCard(
                D2D1::RectF(bx, by, bx + boxW, cardRect.bottom - 12.0f),
                kBgCardHigh,
                kBorderSubtle,
                5.0f,
                1.0f);
            brush_->SetColor(seg.color);
            renderTarget_->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(bx + 10.0f, by + 10.0f, bx + 18.0f, by + 18.0f), 2.0f, 2.0f),
                brush_.Get());
            DrawTextLine(seg.label, D2D1::RectF(bx + 24.0f, by + 6.0f, bx + boxW - 8.0f, by + 22.0f), captionFormat_.Get(), kTextMuted);
            DrawTextLine(seg.valueText, D2D1::RectF(bx + 10.0f, by + 24.0f, bx + boxW - 8.0f, by + 42.0f), monoFormat_.Get(), kTextPrimary);
            DrawTextLine(seg.subText, D2D1::RectF(bx + 10.0f, by + 42.0f, bx + boxW - 8.0f, by + 58.0f), captionFormat_.Get(), kTextSecondary);
            bx += boxW + gap;
        }
    }
}

void D2dDashboard::DrawStatCard(
    D2D1_RECT_F cardRect,
    const std::wstring& title,
    const std::wstring& rightTag,
    D2D1_COLOR_F tagColor,
    const std::vector<StatRow>& rows) {
    DrawRoundedCard(cardRect, kBgCard, kBorderDefault, 8.0f, 1.0f);

    DrawTextLine(
        title,
        D2D1::RectF(cardRect.left + 14.0f, cardRect.top + 10.0f, cardRect.right - 150.0f, cardRect.top + 28.0f),
        captionFormat_.Get(),
        kTextMuted);

    DrawTextLine(
        rightTag,
        D2D1::RectF(cardRect.right - 190.0f, cardRect.top + 10.0f, cardRect.right - 14.0f, cardRect.top + 28.0f),
        monoRightFormat_.Get(),
        tagColor);

    float ry = cardRect.top + 34.0f;
    const float rowH = 24.0f;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (ry + rowH > cardRect.bottom - 6.0f) {
            break;
        }
        if (i > 0) {
            brush_->SetColor(kBorderSubtle);
            renderTarget_->DrawLine(
                D2D1::Point2F(cardRect.left + 14.0f, ry),
                D2D1::Point2F(cardRect.right - 14.0f, ry),
                brush_.Get(),
                1.0f);
        }
        const float midX = cardRect.left + (cardRect.right - cardRect.left) * 0.48f;
        DrawTextLine(rows[i].key, D2D1::RectF(cardRect.left + 14.0f, ry + 3.0f, midX, ry + rowH), bodyFormat_.Get(), kTextSecondary);
        DrawTextLine(rows[i].value, D2D1::RectF(midX, ry + 3.0f, cardRect.right - 14.0f, ry + rowH), monoRightFormat_.Get(), rows[i].valueColor);
        ry += rowH;
    }
}

void D2dDashboard::DrawSectionHeader(
    const std::wstring& title,
    const std::wstring& tag,
    const std::wstring& subtitle,
    const std::wstring& badgeText,
    D2D1_COLOR_F badgeColor,
    const std::wstring& rightMeta,
    float x,
    float width,
    float y) {
    DrawTextLine(title, D2D1::RectF(x, y, x + 280.0f, y + 32.0f), headlineXlFormat_.Get(), kTextPrimary);

    if (!tag.empty()) {
        const float tagX = x + std::min(270.0f, static_cast<float>(title.size()) * 13.0f + 12.0f);
        const float tagW = std::min(190.0f, static_cast<float>(tag.size()) * 7.2f + 18.0f);
        DrawRoundedCard(D2D1::RectF(tagX, y + 5.0f, tagX + tagW, y + 27.0f), kBgCardHigh, kBorderDefault, 4.0f, 1.0f);
        DrawTextLine(tag, D2D1::RectF(tagX, y + 5.0f, tagX + tagW, y + 27.0f), centerFormat_.Get(), kPrimaryLight);
    }

    const float badgeW = 166.0f;
    DrawRoundedCard(
        D2D1::RectF(x + width - badgeW, y + 2.0f, x + width, y + 26.0f),
        D2D1_COLOR_F{badgeColor.r, badgeColor.g, badgeColor.b, 0.16f},
        badgeColor,
        12.0f,
        1.0f);
    DrawTextLine(
        badgeText,
        D2D1::RectF(x + width - badgeW, y + 2.0f, x + width, y + 26.0f),
        centerFormat_.Get(),
        badgeColor);

    DrawTextLine(subtitle, D2D1::RectF(x, y + 34.0f, x + width - 190.0f, y + 54.0f), bodyFormat_.Get(), kTextSecondary);
    DrawTextLine(rightMeta, D2D1::RectF(x + width - 190.0f, y + 34.0f, x + width, y + 54.0f), monoRightFormat_.Get(), kTextMuted);
}

void D2dDashboard::DrawTopBar(const UiRenderSnapshot& snap, float width) {
    brush_->SetColor(kBgLowest);
    renderTarget_->FillRectangle(D2D1::RectF(0, 0, width, kTopBarHeight), brush_.Get());
    brush_->SetColor(kBorderDefault);
    renderTarget_->DrawLine(
        D2D1::Point2F(0, kTopBarHeight), D2D1::Point2F(width, kTopBarHeight), brush_.Get(), 1.0f);

    DrawTextLine(
        L"unifierRam  —  Performance",
        D2D1::RectF(18.0f, 13.0f, 290.0f, 39.0f),
        titleFormat_.Get(),
        kTextPrimary);

    // Live collector pill
    const D2D1_RECT_F pill{275.0f, 14.0f, 445.0f, 38.0f};
    DrawRoundedCard(pill, kBgCardHigh, kBorderDefault, 12.0f, 1.0f);
    brush_->SetColor(kTertiaryEmerald);
    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(288.0f, 26.0f), 3.5f, 3.5f), brush_.Get());
    std::wostringstream pillText;
    pillText << snap.samplingInterval.count() << L"ms · Seq #" << snap.sequenceId;
    DrawTextLine(
        pillText.str(),
        D2D1::RectF(298.0f, 16.0f, 440.0f, 36.0f),
        monoFormat_.Get(),
        kTertiaryEmerald);

    // Right side: Profile segmented pills + Refresh button
    float rx = width - 16.0f;
    const float refreshW = 84.0f;
    DrawPillButton(
        "btn_refresh",
        D2D1::RectF(rx - refreshW, 11.0f, rx, 41.0f),
        L"Refresh",
        false,
        kPrimaryCyan,
        [this]() { controller_.TriggerImmediateRefresh(); },
        false);
    rx -= (refreshW + 10.0f);

    const char* profileNames[] = {"Balanced", "Gaming", "Productivity", "AI"};
    for (int idx = 3; idx >= 0; --idx) {
        const std::string name = profileNames[idx];
        const float w = (name == "Productivity") ? 98.0f : ((name == "AI") ? 46.0f : 74.0f);
        DrawPillButton(
            "prof_" + name,
            D2D1::RectF(rx - w, 11.0f, rx, 41.0f),
            Utf8ToWide(name),
            snap.activeProfileName == name,
            kPrimaryCyan,
            [this, name]() { controller_.SetActiveProfile(name); },
            false);
        rx -= (w + 6.0f);
    }
}

void D2dDashboard::DrawSidebarRail(const UiRenderSnapshot& snap, float height) {
    const float railBottom = height - kFooterHeight;
    brush_->SetColor(kBgRail);
    renderTarget_->FillRectangle(
        D2D1::RectF(0.0f, kTopBarHeight, kSidebarWidth, railBottom), brush_.Get());
    brush_->SetColor(kBorderDefault);
    renderTarget_->DrawLine(
        D2D1::Point2F(kSidebarWidth, kTopBarHeight),
        D2D1::Point2F(kSidebarWidth, railBottom),
        brush_.Get(),
        1.0f);

    DrawTextLine(
        L"PERFORMANCE ADAPTERS",
        D2D1::RectF(14.0f, kTopBarHeight + 10.0f, 196.0f, kTopBarHeight + 26.0f),
        captionFormat_.Get(),
        kTextMuted);
    DrawTextLine(
        L"● LIVE",
        D2D1::RectF(200.0f, kTopBarHeight + 10.0f, kSidebarWidth - 14.0f, kTopBarHeight + 26.0f),
        monoRightFormat_.Get(),
        kPrimaryCyan);

    float y = kTopBarHeight + 32.0f;
    const float tileW = kSidebarWidth - 20.0f;

    auto drawTile = [&](const std::string& id,
                        const std::wstring& title,
                        const std::wstring& sub,
                        const std::wstring& rightVal,
                        D2D1_COLOR_F accent,
                        bool active,
                        const std::vector<double>& spark1,
                        const std::vector<double>* spark2,
                        D2D1_COLOR_F spark2Color,
                        std::function<void()> onClick) {
        const float tileH = 74.0f;
        if (y + tileH > railBottom - 4.0f) {
            return;
        }
        const bool hovered = (hoveredId_ == id);
        const D2D1_RECT_F r{10.0f, y, 10.0f + tileW, y + tileH};
        DrawRoundedCard(
            r,
            active ? kBgCardHigh : (hovered ? ColorFromHex(0x19202C) : kBgCard),
            active ? accent : (hovered ? kBorderHover : kBorderDefault),
            6.0f,
            active ? 1.2f : 1.0f);
        if (active) {
            brush_->SetColor(accent);
            renderTarget_->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(r.left, r.top + 8.0f, r.left + 3.5f, r.bottom - 8.0f), 1.5f, 1.5f),
                brush_.Get());
        }

        DrawTextLine(title, D2D1::RectF(r.left + 12.0f, r.top + 6.0f, r.right - 56.0f, r.top + 23.0f), bodyBoldFormat_.Get(), kTextPrimary);
        DrawTextLine(rightVal, D2D1::RectF(r.right - 74.0f, r.top + 6.0f, r.right - 10.0f, r.top + 23.0f), monoRightFormat_.Get(), accent);
        DrawTextLine(sub, D2D1::RectF(r.left + 12.0f, r.top + 23.0f, r.right - 10.0f, r.top + 38.0f), captionFormat_.Get(), kTextMuted);

        DrawSparkline(
            D2D1::RectF(r.left + 10.0f, r.top + 41.0f, r.right - 10.0f, r.bottom - 6.0f),
            spark1,
            accent,
            spark2,
            spark2Color);

        hitZones_.push_back(HitZone{id, r, std::move(onClick), true, false});
        y += tileH + 7.0f;
    };

    // 1. Unified Memory (RAM + VRAM)
    drawTile(
        "rail_unified",
        L"Unified Memory",
        L"RAM + VRAM · " + FormatBytesShortW(snap.unified.combinedPhysicalHardwareBytes),
        FormatPercentW(snap.unified.combinedActivePercent, 0),
        kPrimaryCyan,
        snap.activeSection == UiSection::UnifiedMemory,
        snap.systemRamHistoryPct,
        &snap.gpuLocalHistoryPct,
        kSecondaryViolet,
        [this]() {
            scrollY_ = 0.0f;
            controller_.SetActiveSection(UiSection::UnifiedMemory);
        });

    // 2. System Memory (RAM)
    drawTile(
        "rail_ram",
        L"Memory (RAM)",
        FormatBytesShortW(snap.unified.systemInUseBytes) + L" / " +
            FormatBytesShortW(snap.unified.systemTotalPhysicalBytes),
        FormatPercentW(snap.unified.systemRamUsagePercent, 0),
        kPrimaryCyan,
        snap.activeSection == UiSection::SystemRam,
        snap.systemRamHistoryPct,
        &snap.commitHistoryPct,
        kSecondaryViolet,
        [this]() {
            scrollY_ = 0.0f;
            controller_.SetActiveSection(UiSection::SystemRam);
        });

    // 3..N. Enumerated GPU Adapters
    for (const auto& ad : snap.adapters) {
        const bool isUma = ad.sample.d3d12Architecture.supported && ad.sample.d3d12Architecture.uma;
        const D2D1_COLOR_F accent =
            (ad.sample.kind == hardware::AdapterKind::Software)
                ? kTextSecondary
                : (isUma ? kTertiaryEmerald : kSecondaryViolet);

        std::wstring sub;
        if (isUma) {
            sub = L"UMA · " + FormatBytesShortW(ad.sample.dedicatedVideoMemoryBytes) +
                  L" + " + FormatBytesShortW(ad.sample.sharedSystemMemoryBytes);
        } else {
            sub = std::wstring(ad.sample.kind == hardware::AdapterKind::Software ? L"SW · " : L"dGPU · ") +
                  FormatBytesShortW(ad.sample.dedicatedVideoMemoryBytes) + L" VRAM";
        }
        const auto ratio = ad.sample.localSegment.UsageRatio();
        const std::wstring pct =
            ratio.has_value() ? FormatPercentW(*ratio * 100.0, 0) : L"N/A";

        drawTile(
            "rail_gpu_" + std::to_string(ad.sample.adapterIndex),
            L"GPU " + std::to_wstring(ad.sample.adapterIndex) + L" · " +
                ShortAdapterNameW(ad.sample.description),
            sub,
            pct,
            accent,
            snap.activeSection == UiSection::AdapterDetail &&
                snap.selectedAdapterIndex == ad.sample.adapterIndex,
            ad.localHistoryPct,
            ad.sample.nonLocalSegment.supported ? &ad.nonLocalHistoryPct : nullptr,
            kPrimaryCyan,
            [this, idx = ad.sample.adapterIndex]() {
                scrollY_ = 0.0f;
                controller_.SelectAdapterSection(idx);
            });
    }

    // N+1. D3D12 Benchmark Lab
    std::wstring benchVal = L"Ready";
    std::wstring benchSub = L"Baseline vs Placed Reuse";
    if (snap.experimentRunning) {
        benchVal = L"Busy";
        benchSub = L"Running on GPU...";
    } else if (snap.latestExperiment.has_value() && snap.latestExperiment->success) {
        std::wostringstream ds;
        ds << std::fixed << std::setprecision(0)
           << snap.latestExperiment->comparison.avgLatencyDeltaPercent << L"%";
        benchVal = ds.str();
        benchSub = L"Placed Reuse Latency";
    }
    drawTile(
        "rail_bench",
        L"D3D12 Benchmark Lab",
        benchSub,
        benchVal,
        kPrimaryLight,
        snap.activeSection == UiSection::BenchmarkLab,
        snap.gpuLocalHistoryPct,
        nullptr,
        kPrimaryCyan,
        [this]() {
            scrollY_ = 0.0f;
            controller_.SetActiveSection(UiSection::BenchmarkLab);
        });

    // N+2. Policy, Safety & IPC
    drawTile(
        "rail_policy",
        L"Policy, Safety & IPC",
        snap.serviceConnected ? L"Service IPC · Armed" : L"Direct Core · Armed",
        Utf8ToWide(memory::ToString(snap.unified.worstPressure)),
        ColorForPressure(snap.unified.worstPressure),
        snap.activeSection == UiSection::PolicyAndSafety,
        snap.commitHistoryPct,
        nullptr,
        kTextMuted,
        [this]() {
            scrollY_ = 0.0f;
            controller_.SetActiveSection(UiSection::PolicyAndSafety);
        });
}

void D2dDashboard::DrawUnifiedMemoryView(
    const UiRenderSnapshot& snap,
    float x,
    float width,
    float startY,
    float& outBottom) {
    float y = startY;
    const auto& u = snap.unified;

    const bool hostLow = snap.anySystemRamLow || snap.anySystemCommitLow;
    const memory::PressureLevel overallPressure =
        hostLow && u.worstPressure == memory::PressureLevel::Normal
            ? memory::PressureLevel::Warning
            : u.worstPressure;
    const D2D1_COLOR_F badgeColor = ColorForPressure(overallPressure);
    const std::wstring badgeText =
        hostLow ? L"LOW HOST RAM GUARD"
                : (L"● " + Utf8ToWide(memory::ToString(u.worstPressure)) + L" PRESSURE");

    std::wostringstream sub;
    sub << L"Combined Physical RAM (" << FormatBytesShortW(u.systemTotalPhysicalBytes)
        << L") + Distinct Dedicated VRAM (" << FormatBytesShortW(u.distinctDedicatedVramBytes)
        << L") = " << FormatBytesShortW(u.combinedPhysicalHardwareBytes)
        << L" Hardware Memory · WDDM Shared Pool " << FormatBytesShortW(u.sharedGpuSystemPoolBytes);

    DrawSectionHeader(
        L"Unified Memory",
        L"RAM + VRAM",
        sub.str(),
        badgeText,
        badgeColor,
        L"Sampling: " + std::to_wstring(snap.samplingInterval.count()) + L"ms DXGI/WDDM",
        x,
        width,
        y);
    y += 66.0f;

    // 1. 60-Second Area Grid Graph
    const float graphH = 236.0f;
    std::wostringstream rightStat;
    rightStat << L"RAM " << FormatPercentW(u.systemRamUsagePercent)
              << L"  |  Combined " << FormatPercentW(u.combinedActivePercent);
    DrawTimeSeriesGraph(
        D2D1::RectF(x, y, x + width, y + graphH),
        L"Unified Hardware Memory Utilization %",
        L"(Past 60 Seconds)",
        rightStat.str(),
        {
            ChartSeries{&snap.systemRamHistoryPct, kPrimaryCyan, 0.22f, false, 2.2f},
            ChartSeries{&snap.commitHistoryPct, kSecondaryViolet, 0.12f, true, 1.6f},
            ChartSeries{&snap.gpuLocalHistoryPct, kTertiaryEmerald, 0.14f, false, 1.8f}
        },
        {
            {L"System RAM (" + FormatBytesShortW(u.systemInUseBytes) + L" · " +
                 FormatPercentW(u.systemRamUsagePercent) + L")",
             kPrimaryCyan},
            {L"Commit Charge (" + FormatPercentW(u.commitUsagePercent) + L")", kSecondaryViolet},
            {L"GPU Process Local (" + FormatBytesShortW(u.totalProcessLocalUsageBytes) + L")",
             kTertiaryEmerald}
        });
    y += graphH + 14.0f;

    // 2. Combined Hardware Memory Composition Stacked Bar
    const double totalPhys =
        static_cast<double>(std::max<std::uint64_t>(1, u.combinedPhysicalHardwareBytes));
    const float compH = 148.0f;
    DrawCompositionBar(
        D2D1::RectF(x, y, x + width, y + compH),
        L"Combined Hardware Memory Composition",
        L"(" + FormatBytesShortW(u.combinedPhysicalHardwareBytes) + L" Physical Total)",
        L"RAM In-Use + VRAM Pool",
        {
            CompositionSegment{
                L"ACTIVE RAM (HOST)",
                FormatBytesShortW(u.systemInUseBytes),
                FormatPercentW((static_cast<double>(u.systemInUseBytes) / totalPhys) * 100.0) +
                    L" of combined",
                static_cast<double>(u.systemInUseBytes) / totalPhys,
                kPrimaryCyan},
            CompositionSegment{
                L"DEDICATED GPU VRAM",
                FormatBytesShortW(u.distinctDedicatedVramBytes),
                FormatPercentW((static_cast<double>(u.distinctDedicatedVramBytes) / totalPhys) * 100.0) +
                    L" hardware VRAM",
                static_cast<double>(u.distinctDedicatedVramBytes) / totalPhys,
                kSecondaryViolet},
            CompositionSegment{
                L"AVAILABLE HOST RAM",
                FormatBytesShortW(u.systemAvailableBytes),
                FormatPercentW((static_cast<double>(u.systemAvailableBytes) / totalPhys) * 100.0) +
                    L" free / standby",
                static_cast<double>(u.systemAvailableBytes) / totalPhys,
                kSlateSegment},
            CompositionSegment{
                L"WDDM SHARED POOL",
                FormatBytesShortW(u.sharedGpuSystemPoolBytes),
                L"Host-RAM backed (not extra VRAM)",
                0.03,
                kTertiaryEmerald}
        });
    y += compH + 14.0f;

    // 3. Two-Column Dense Task Manager Telemetry Grid
    const float gap = 14.0f;
    const float colW = (width - gap) * 0.5f;
    const float gridH = 208.0f;

    std::vector<StatRow> leftRows = {
        {L"In use (System RAM)",
         FormatBytesShortW(u.systemInUseBytes) + L" (" +
             FormatPercentW(u.systemRamUsagePercent, 0) + L")",
         kPrimaryLight},
        {L"Available Physical", FormatBytesShortW(u.systemAvailableBytes), kTextPrimary},
        {L"Committed",
         FormatBytesShortW(u.systemCommittedBytes) + L" / " +
             FormatBytesShortW(u.systemCommitLimitBytes),
         kTextPrimary}};
    if (snap.systemMemory.performanceInfoValid) {
        leftRows.push_back(
            {L"Cached (System Cache)", FormatBytesShortW(snap.systemMemory.systemCacheBytes), kTertiaryEmerald});
        leftRows.push_back(
            {L"Paged pool", FormatBytesShortW(snap.systemMemory.kernelPagedBytes), kTextPrimary});
        leftRows.push_back(
            {L"Non-paged pool", FormatBytesShortW(snap.systemMemory.kernelNonPagedBytes), kTextPrimary});
        leftRows.push_back(
            {L"Processes / Threads",
             std::to_wstring(snap.systemMemory.processCount) + L" / " +
                 std::to_wstring(snap.systemMemory.threadCount),
             kTextSecondary});
    }

    DrawStatCard(
        D2D1::RectF(x, y, x + colW, y + gridH),
        L"HOST PHYSICAL SYSTEM RAM",
        L"GlobalMemoryStatusEx",
        kPrimaryCyan,
        leftRows);

    std::vector<StatRow> rightRows = {
        {L"Distinct Dedicated VRAM", FormatBytesShortW(u.distinctDedicatedVramBytes), kSecondaryViolet},
        {L"WDDM Shared GPU Pool", FormatBytesShortW(u.sharedGpuSystemPoolBytes) + L" (Host Backed)", kTertiaryEmerald},
        {L"Combined Physical (RAM+VRAM)", FormatBytesShortW(u.combinedPhysicalHardwareBytes), kPrimaryLight},
        {L"Process Local Usage / Budget",
         FormatBytesShortW(u.totalProcessLocalUsageBytes) + L" / " +
             FormatBytesShortW(u.totalProcessLocalBudgetBytes),
         kTextPrimary},
        {L"Process Non-Local / Budget",
         FormatBytesShortW(u.totalProcessNonLocalUsageBytes) + L" / " +
             FormatBytesShortW(u.totalProcessNonLocalBudgetBytes),
         kTextPrimary}};

    for (const auto& ad : snap.adapters) {
        if (ad.sample.kind != hardware::AdapterKind::Hardware) {
            continue;
        }
        const std::wstring archTag = ad.sample.d3d12Architecture.uma
                                         ? (ad.sample.d3d12Architecture.cacheCoherentUma
                                                ? L"CacheCoherentUMA"
                                                : L"UMA")
                                         : L"Discrete Non-UMA";
        rightRows.push_back(
            {L"GPU " + std::to_wstring(ad.sample.adapterIndex) + L" Architecture",
             ShortAdapterNameW(ad.sample.description) + L" (" + archTag + L")",
             ad.sample.d3d12Architecture.uma ? kTertiaryEmerald : kSecondaryViolet});
    }

    DrawStatCard(
        D2D1::RectF(x + colW + gap, y, x + width, y + gridH),
        L"GPU & WDDM UNIFIED TOPOLOGY",
        L"DXGI 1.4 / D3D12",
        kSecondaryViolet,
        rightRows);

    y += gridH + 14.0f;

    // 4. Bottom Advisory Policy Banner
    const float bannerH = 90.0f;
    DrawRoundedCard(D2D1::RectF(x, y, x + width, y + bannerH), kBgCard, kBorderDefault, 8.0f, 1.0f);
    std::wstring policyTitle = L"Unified Memory Advisory Policy (" + Utf8ToWide(snap.activeProfileName) + L"):";
    std::wstring primaryAction = L"None";
    std::wstring primaryReason = L"No hardware adapters detected.";
    if (!snap.adapters.empty()) {
        primaryAction = Utf8ToWide(memory::ToString(snap.adapters.front().recommendation.primaryAction));
        primaryReason = Utf8ToWide(snap.adapters.front().recommendation.reason);
    }
    DrawTextLine(policyTitle, D2D1::RectF(x + 16.0f, y + 12.0f, x + 350.0f, y + 32.0f), bodyBoldFormat_.Get(), kTextPrimary);
    DrawRoundedCard(
        D2D1::RectF(x + 356.0f, y + 11.0f, x + 556.0f, y + 33.0f),
        ColorFromHex(0x38BDF8, 0.20f),
        kPrimaryCyan,
        4.0f,
        1.0f);
    DrawTextLine(primaryAction, D2D1::RectF(x + 356.0f, y + 11.0f, x + 556.0f, y + 33.0f), centerFormat_.Get(), kPrimaryLight);

    DrawTextLine(
        primaryReason,
        D2D1::RectF(x + 16.0f, y + 38.0f, x + width - 250.0f, y + 80.0f),
        captionFormat_.Get(),
        kTextSecondary);

    DrawPillButton(
        "btn_goto_bench",
        D2D1::RectF(x + width - 226.0f, y + 26.0f, x + width - 16.0f, y + 60.0f),
        L"Open Benchmark Lab ->",
        true,
        kPrimaryCyan,
        [this]() {
            scrollY_ = 0.0f;
            controller_.SetActiveSection(UiSection::BenchmarkLab);
        },
        true);

    outBottom = y + bannerH + 16.0f;
}

void D2dDashboard::DrawSystemRamView(
    const UiRenderSnapshot& snap,
    float x,
    float width,
    float startY,
    float& outBottom) {
    float y = startY;
    const auto& u = snap.unified;
    const D2D1_COLOR_F badgeColor = snap.anySystemRamLow ? kAmber : kTertiaryEmerald;

    DrawSectionHeader(
        L"Memory (System RAM)",
        FormatBytesShortW(u.systemTotalPhysicalBytes),
        L"Host physical RAM, system commit charge, and kernel memory pools",
        snap.anySystemRamLow ? L"LOW AVAILABLE RAM" : L"HEALTHY HEADROOM",
        badgeColor,
        std::to_wstring(snap.systemMemory.memoryLoadPercent) + L"% Load",
        x,
        width,
        y);
    y += 66.0f;

    const float graphH = 240.0f;
    DrawTimeSeriesGraph(
        D2D1::RectF(x, y, x + width, y + graphH),
        L"Physical RAM & Commit Utilization %",
        L"(Past 60 Seconds)",
        FormatBytesShortW(u.systemInUseBytes) + L" / " + FormatBytesShortW(u.systemTotalPhysicalBytes),
        {
            ChartSeries{&snap.systemRamHistoryPct, kPrimaryCyan, 0.24f, false, 2.2f},
            ChartSeries{&snap.commitHistoryPct, kSecondaryViolet, 0.14f, true, 1.8f}
        },
        {
            {L"In Use Physical (" + FormatPercentW(u.systemRamUsagePercent) + L")", kPrimaryCyan},
            {L"Commit Charge (" + FormatPercentW(u.commitUsagePercent) + L")", kSecondaryViolet}
        });
    y += graphH + 14.0f;

    const double totalRam =
        static_cast<double>(std::max<std::uint64_t>(1, u.systemTotalPhysicalBytes));
    const float compH = 148.0f;
    DrawCompositionBar(
        D2D1::RectF(x, y, x + width, y + compH),
        L"Physical Memory Composition",
        L"(" + FormatBytesShortW(u.systemTotalPhysicalBytes) + L")",
        L"Available: " + FormatBytesShortW(u.systemAvailableBytes),
        {
            CompositionSegment{
                L"IN USE RAM",
                FormatBytesShortW(u.systemInUseBytes),
                FormatPercentW(u.systemRamUsagePercent),
                static_cast<double>(u.systemInUseBytes) / totalRam,
                kPrimaryCyan},
            CompositionSegment{
                L"SYSTEM CACHE",
                FormatBytesShortW(snap.systemMemory.systemCacheBytes),
                L"OS standby/file cache",
                static_cast<double>(std::min(snap.systemMemory.systemCacheBytes, u.systemAvailableBytes)) /
                    totalRam,
                kTertiaryEmerald},
            CompositionSegment{
                L"FREE / OTHER AVAIL",
                FormatBytesShortW(u.systemAvailableBytes),
                L"Available physical",
                static_cast<double>(u.systemAvailableBytes) / totalRam,
                kSlateSegment}
        });
    y += compH + 14.0f;

    const float gridH = 200.0f;
    std::vector<StatRow> rows = {
        {L"Total Physical RAM", FormatBytesShortW(u.systemTotalPhysicalBytes), kTextPrimary},
        {L"In Use", FormatBytesShortW(u.systemInUseBytes), kPrimaryLight},
        {L"Available", FormatBytesShortW(u.systemAvailableBytes), kTertiaryEmerald},
        {L"Committed",
         FormatBytesShortW(u.systemCommittedBytes) + L" / " +
             FormatBytesShortW(u.systemCommitLimitBytes),
         kTextPrimary},
        {L"System Cache", FormatBytesShortW(snap.systemMemory.systemCacheBytes), kTextPrimary},
        {L"Paged / Non-Paged Pool",
         FormatBytesShortW(snap.systemMemory.kernelPagedBytes) + L" / " +
             FormatBytesShortW(snap.systemMemory.kernelNonPagedBytes),
         kTextSecondary},
        {L"Processes / Threads / Handles",
         std::to_wstring(snap.systemMemory.processCount) + L" / " +
             std::to_wstring(snap.systemMemory.threadCount) + L" / " +
             std::to_wstring(snap.systemMemory.handleCount),
         kTextMuted}};
    DrawStatCard(
        D2D1::RectF(x, y, x + width, y + gridH),
        L"WINDOWS MEMORY TELEMETRY",
        L"Pipeline " + std::to_wstring(snap.pipelineSize) + L"/" + std::to_wstring(snap.pipelineCapacity),
        kPrimaryCyan,
        rows);

    outBottom = y + gridH + 16.0f;
}

void D2dDashboard::DrawAdapterDetailView(
    const UiRenderSnapshot& snap,
    float x,
    float width,
    float startY,
    float& outBottom) {
    float y = startY;
    if (snap.adapters.empty()) {
        DrawTextLine(L"No DXGI adapters enumerated.", D2D1::RectF(x, y, x + width, y + 32.0f), headingFormat_.Get(), kRed);
        outBottom = y + 48.0f;
        return;
    }

    const AdapterViewModel* target = &snap.adapters.front();
    for (const auto& ad : snap.adapters) {
        if (ad.sample.adapterIndex == snap.selectedAdapterIndex) {
            target = &ad;
            break;
        }
    }

    const auto& ad = *target;
    const bool isUma = ad.sample.d3d12Architecture.supported && ad.sample.d3d12Architecture.uma;
    const std::uint64_t totalGpuMem =
        ad.sample.dedicatedVideoMemoryBytes + ad.sample.sharedSystemMemoryBytes;
    const D2D1_COLOR_F accent = isUma ? kTertiaryEmerald : kSecondaryViolet;

    std::wostringstream sub;
    sub << Utf8ToWide(hardware::ToString(ad.sample.d3d12Architecture.Classify()))
        << L"  ·  Dedicated VRAM " << FormatBytesShortW(ad.sample.dedicatedVideoMemoryBytes)
        << L" + Shared System " << FormatBytesShortW(ad.sample.sharedSystemMemoryBytes)
        << L" = " << FormatBytesShortW(totalGpuMem) << L" Total GPU Memory";

    DrawSectionHeader(
        L"GPU " + std::to_wstring(ad.sample.adapterIndex),
        Utf8ToWide(ad.sample.description),
        sub.str(),
        Utf8ToWide(memory::ToString(ad.pressure.level)) + L" Pressure",
        ColorForPressure(ad.pressure.level),
        Utf8ToWide(hardware::ToString(ad.sample.kind)),
        x,
        width,
        y);
    y += 66.0f;

    const float graphH = 228.0f;
    const auto localRatio = ad.sample.localSegment.UsageRatio();
    const auto nonLocalRatio = ad.sample.nonLocalSegment.UsageRatio();
    DrawTimeSeriesGraph(
        D2D1::RectF(x, y, x + width, y + graphH),
        L"DXGI Segment Budget Utilization % (Current Process)",
        L"(Past 60 Seconds)",
        localRatio.has_value() ? FormatPercentW(*localRatio * 100.0) : L"Unsupported",
        {
            ChartSeries{&ad.localHistoryPct, accent, 0.24f, false, 2.2f},
            ChartSeries{
                ad.sample.nonLocalSegment.supported ? &ad.nonLocalHistoryPct : nullptr,
                kPrimaryCyan,
                0.14f,
                true,
                1.8f}
        },
        {
            {L"Local Segment (" +
                 (ad.sample.localSegment.supported
                      ? (FormatBytesShortW(ad.sample.localSegment.currentUsageBytes) + L" / " +
                         FormatBytesShortW(ad.sample.localSegment.budgetBytes))
                      : L"Unsupported") +
                 L")",
             accent},
            {L"Non-Local Segment (" +
                 (ad.sample.nonLocalSegment.supported
                      ? (FormatBytesShortW(ad.sample.nonLocalSegment.currentUsageBytes) + L" / " +
                         FormatBytesShortW(ad.sample.nonLocalSegment.budgetBytes))
                      : L"Unsupported") +
                 L")",
             kPrimaryCyan}
        });
    y += graphH + 14.0f;

    const double totalDenom = static_cast<double>(std::max<std::uint64_t>(1, totalGpuMem));
    const float compH = 148.0f;
    DrawCompositionBar(
        D2D1::RectF(x, y, x + width, y + compH),
        L"GPU Addressable Memory Topology",
        L"(" + FormatBytesShortW(totalGpuMem) + L" Total GPU)",
        isUma ? L"UMA (Shares System RAM)" : L"Discrete + WDDM Shared",
        {
            CompositionSegment{
                L"DEDICATED VRAM",
                FormatBytesShortW(ad.sample.dedicatedVideoMemoryBytes),
                FormatPercentW((static_cast<double>(ad.sample.dedicatedVideoMemoryBytes) / totalDenom) * 100.0),
                static_cast<double>(ad.sample.dedicatedVideoMemoryBytes) / totalDenom,
                kSecondaryViolet},
            CompositionSegment{
                L"SHARED SYSTEM MEMORY",
                FormatBytesShortW(ad.sample.sharedSystemMemoryBytes),
                L"Host-RAM backed",
                static_cast<double>(ad.sample.sharedSystemMemoryBytes) / totalDenom,
                kTertiaryEmerald},
            CompositionSegment{
                L"LOCAL OS BUDGET",
                ad.sample.localSegment.supported ? FormatBytesShortW(ad.sample.localSegment.budgetBytes)
                                                 : L"Unsupported",
                L"Current process budget",
                0.0,
                kPrimaryCyan}
        });
    y += compH + 14.0f;

    const float gap = 14.0f;
    const float colW = (width - gap) * 0.5f;
    const float statsH = 180.0f;

    std::vector<StatRow> archRows = {
        {L"D3D12 Support", ad.sample.d3d12Architecture.supported ? L"Supported" : L"Unsupported", kTextPrimary},
        {L"UMA / CacheCoherentUMA",
         std::wstring(ad.sample.d3d12Architecture.uma ? L"true" : L"false") + L" / " +
             (ad.sample.d3d12Architecture.cacheCoherentUma ? L"true" : L"false"),
         isUma ? kTertiaryEmerald : kSecondaryViolet},
        {L"TileBasedRenderer / IsolatedMMU",
         std::wstring(ad.sample.d3d12Architecture.tileBasedRenderer ? L"true" : L"false") + L" / " +
             (ad.sample.d3d12Architecture.isolatedMmu ? L"true" : L"false"),
         kTextPrimary},
        {L"Feature Query Level",
         ad.sample.d3d12Architecture.usedArchitecture1Query ? L"ARCHITECTURE1" : L"ARCHITECTURE",
         kPrimaryLight},
        {L"Vendor / Device ID",
         [&]() {
             std::wostringstream ss;
             ss << L"0x" << std::uppercase << std::hex << std::setw(4) << std::setfill(L'0')
                << ad.staticInfo.vendorId << L" / 0x" << std::setw(4) << ad.staticInfo.deviceId;
             return ss.str();
         }(),
         kTextSecondary}};
    DrawStatCard(
        D2D1::RectF(x, y, x + colW, y + statsH),
        L"DIRECT3D 12 ARCHITECTURE",
        L"Node 0",
        kPrimaryCyan,
        archRows);

    std::vector<StatRow> segRows = {
        {L"Local Budget",
         ad.sample.localSegment.supported ? FormatBytesShortW(ad.sample.localSegment.budgetBytes) : L"Unsupported",
         kTextPrimary},
        {L"Local Usage / Reserve",
         ad.sample.localSegment.supported
             ? (FormatBytesShortW(ad.sample.localSegment.currentUsageBytes) + L" / " +
                FormatBytesShortW(ad.sample.localSegment.availableForReservationBytes))
             : L"Unsupported",
         kPrimaryLight},
        {L"Non-Local Budget",
         ad.sample.nonLocalSegment.supported ? FormatBytesShortW(ad.sample.nonLocalSegment.budgetBytes) : L"Unsupported",
         kTextPrimary},
        {L"Non-Local Usage",
         ad.sample.nonLocalSegment.supported ? FormatBytesShortW(ad.sample.nonLocalSegment.currentUsageBytes) : L"Unsupported",
         kTextSecondary},
        {L"Advisory Action",
         Utf8ToWide(memory::ToString(ad.recommendation.primaryAction)),
         ColorForPressure(ad.pressure.level)}};
    DrawStatCard(
        D2D1::RectF(x + colW + gap, y, x + width, y + statsH),
        L"DXGI MEMORY BUDGETS",
        Utf8ToWide(memory::ToString(ad.pressure.validity)),
        accent,
        segRows);

    y += statsH + 14.0f;

    const float bannerH = 74.0f;
    DrawRoundedCard(D2D1::RectF(x, y, x + width, y + bannerH), kBgCard, kBorderDefault, 8.0f, 1.0f);
    DrawTextLine(
        L"Advisory Reason: " + Utf8ToWide(ad.recommendation.reason),
        D2D1::RectF(x + 16.0f, y + 12.0f, x + width - 220.0f, y + 62.0f),
        bodyFormat_.Get(),
        kTextSecondary);
    DrawPillButton(
        "btn_bench_this_gpu",
        D2D1::RectF(x + width - 204.0f, y + 18.0f, x + width - 16.0f, y + 54.0f),
        L"Benchmark This GPU",
        true,
        accent,
        [this]() {
            scrollY_ = 0.0f;
            controller_.SetActiveSection(UiSection::BenchmarkLab);
        },
        true);

    outBottom = y + bannerH + 16.0f;
}

void D2dDashboard::DrawBenchmarkView(
    const UiRenderSnapshot& snap,
    float x,
    float width,
    float startY,
    float& outBottom) {
    float y = startY;
    DrawSectionHeader(
        L"D3D12 Benchmark Lab",
        L"Baseline vs Placed Reuse",
        L"Measures committed per-iteration allocations against fence-retired placed heap reuse",
        snap.experimentRunning ? L"RUNNING ON GPU" : L"READY",
        snap.experimentRunning ? kAmber : kTertiaryEmerald,
        L"Profile: " + Utf8ToWide(snap.activeProfileName),
        x,
        width,
        y);
    y += 66.0f;

    const float ctrlH = 140.0f;
    DrawRoundedCard(D2D1::RectF(x, y, x + width, y + ctrlH), kBgCard, kBorderDefault, 8.0f, 1.0f);

    DrawTextLine(L"Target Adapter:", D2D1::RectF(x + 16.0f, y + 16.0f, x + 128.0f, y + 42.0f), bodyFormat_.Get(), kTextSecondary);
    float ax = x + 132.0f;
    for (const auto& ad : snap.adapters) {
        const float w = 178.0f;
        if (ax + w > x + width - 16.0f) {
            break;
        }
        DrawPillButton(
            "exp_ad_" + std::to_string(ad.sample.adapterIndex),
            D2D1::RectF(ax, y + 14.0f, ax + w, y + 42.0f),
            L"[" + std::to_wstring(ad.sample.adapterIndex) + L"] " + ShortAdapterNameW(ad.sample.description),
            snap.selectedAdapterIndex == ad.sample.adapterIndex,
            kPrimaryCyan,
            [this, idx = ad.sample.adapterIndex]() { controller_.SelectTargetAdapter(idx); },
            true);
        ax += w + 8.0f;
    }

    DrawTextLine(L"Workload Config:", D2D1::RectF(x + 16.0f, y + 58.0f, x + 128.0f, y + 84.0f), bodyFormat_.Get(), kTextSecondary);
    float bx = x + 132.0f;
    for (std::uint32_t iters : {10u, 20u, 40u}) {
        DrawPillButton(
            "exp_iter_" + std::to_string(iters),
            D2D1::RectF(bx, y + 56.0f, bx + 58.0f, y + 84.0f),
            std::to_wstring(iters) + L"x",
            snap.expIterations == iters,
            kPrimaryCyan,
            [this, iters]() { controller_.SetExperimentIterations(iters); },
            true);
        bx += 64.0f;
    }
    bx += 10.0f;
    for (std::uint32_t kb : {256u, 512u, 2048u}) {
        const std::wstring lbl = (kb >= 1024u) ? (std::to_wstring(kb / 1024u) + L" MiB")
                                               : (std::to_wstring(kb) + L" KiB");
        DrawPillButton(
            "exp_kb_" + std::to_string(kb),
            D2D1::RectF(bx, y + 56.0f, bx + 74.0f, y + 84.0f),
            lbl,
            snap.expBufferSizeKb == kb,
            kPrimaryCyan,
            [this, kb]() { controller_.SetExperimentBufferKb(kb); },
            true);
        bx += 80.0f;
    }

    DrawPillButton(
        "btn_run_exp",
        D2D1::RectF(x + width - 216.0f, y + 56.0f, x + width - 16.0f, y + 86.0f),
        snap.experimentRunning ? L"Running..." : L"Run D3D12 Experiment",
        true,
        snap.experimentRunning ? kAmber : kTertiaryEmerald,
        [this]() { controller_.StartExperimentAsync(); },
        true);

    DrawTextLine(
        L"Status: " + Utf8ToWide(snap.experimentStatus),
        D2D1::RectF(x + 16.0f, y + 100.0f, x + width - 16.0f, y + 126.0f),
        captionFormat_.Get(),
        snap.experimentRunning ? kAmber : kTextSecondary);
    y += ctrlH + 14.0f;

    if (snap.latestExperiment.has_value() && snap.latestExperiment->success) {
        const auto& comp = snap.latestExperiment->comparison;
        const float gap = 14.0f;
        const float colW = (width - gap) * 0.5f;
        const float compH = 166.0f;

        DrawStatCard(
            D2D1::RectF(x, y, x + colW, y + compH),
            L"BASELINE (COMMITTED ALLOCATIONS)",
            Utf8ToWide(comp.adapterDescription),
            kTextSecondary,
            {
                {L"Average Latency", FormatMsW(comp.baseline.avgMs), kTextPrimary},
                {L"P95 / P99 Latency",
                 FormatMsW(comp.baseline.p95Ms) + L" / " + FormatMsW(comp.baseline.p99Ms),
                 kTextPrimary},
                {L"Est FPS / 1% Low",
                 [&]() {
                     std::wostringstream ss;
                     ss << std::fixed << std::setprecision(1) << comp.baseline.estimatedAvgFps
                        << L" / " << comp.baseline.estimated1PercentLowFps;
                     return ss.str();
                 }(),
                 kTextSecondary},
                {L"Peak Local Usage", FormatBytesShortW(comp.baseline.peakLocalUsageBytes), kTextSecondary}});

        const D2D1_COLOR_F deltaCol =
            comp.regressionDetected ? kRed : (comp.avgLatencyDeltaPercent < -2.0 ? kTertiaryEmerald : kPrimaryLight);
        DrawStatCard(
            D2D1::RectF(x + colW + gap, y, x + width, y + compH),
            L"OPTIMIZED (PLACED-HEAP REUSE)",
            Utf8ToWide(comp.verdict),
            deltaCol,
            {
                {L"Average Latency", FormatMsW(comp.optimized.avgMs), deltaCol},
                {L"P95 / P99 Latency",
                 FormatMsW(comp.optimized.p95Ms) + L" / " + FormatMsW(comp.optimized.p99Ms),
                 deltaCol},
                {L"Est FPS / 1% Low",
                 [&]() {
                     std::wostringstream ss;
                     ss << std::fixed << std::setprecision(1) << comp.optimized.estimatedAvgFps
                        << L" / " << comp.optimized.estimated1PercentLowFps;
                     return ss.str();
                 }(),
                 kPrimaryLight},
                {L"Peak Local Usage", FormatBytesShortW(comp.optimized.peakLocalUsageBytes), kTextSecondary}});
        y += compH + 14.0f;
    }

    const float rowH = 24.0f;
    const float histH = 56.0f + static_cast<float>(std::max<std::size_t>(1, snap.history.size())) * rowH;
    DrawRoundedCard(D2D1::RectF(x, y, x + width, y + histH), kBgCard, kBorderDefault, 8.0f, 1.0f);
    DrawTextLine(
        L"Recorded Benchmark History (SQLite: " + Utf8ToWide(snap.dbPath) + L")",
        D2D1::RectF(x + 16.0f, y + 12.0f, x + width - 16.0f, y + 32.0f),
        headingFormat_.Get(),
        kTextPrimary);

    if (snap.history.empty()) {
        DrawTextLine(
            L"No benchmark runs recorded yet. Click 'Run D3D12 Experiment' above.",
            D2D1::RectF(x + 16.0f, y + 40.0f, x + width - 16.0f, y + 64.0f),
            bodyFormat_.Get(),
            kTextSecondary);
    } else {
        float ry = y + 38.0f;
        for (const auto& rec : snap.history) {
            std::wostringstream row;
            row << L"#" << rec.id << L" [" << Utf8ToWide(rec.recordedAtUtc) << L"]  "
                << Utf8ToWide(rec.adapterDescription) << L" (" << Utf8ToWide(rec.profileName)
                << L")  |  base " << FormatMsW(rec.baselineAvgMs)
                << L" -> opt " << FormatMsW(rec.optimizedAvgMs)
                << L"  |  " << Utf8ToWide(rec.verdict);
            DrawTextLine(
                row.str(),
                D2D1::RectF(x + 16.0f, ry, x + width - 16.0f, ry + rowH),
                monoFormat_.Get(),
                rec.regressionDetected ? kRed : kTextSecondary);
            ry += rowH;
        }
    }

    outBottom = y + histH + 16.0f;
}

void D2dDashboard::DrawPolicySafetyView(
    const UiRenderSnapshot& snap,
    float x,
    float width,
    float startY,
    float& outBottom) {
    float y = startY;
    DrawSectionHeader(
        L"Policy, Safety & IPC",
        Utf8ToWide(snap.activeProfileName),
        Utf8ToWide(snap.activeProfileDescription),
        snap.safetyInFallback ? L"FALLBACK ACTIVE" : L"SAFETY ARMED",
        snap.safetyInFallback ? kAmber : kTertiaryEmerald,
        snap.serviceConnected ? L"Service IPC Online" : L"Direct Core Mode",
        x,
        width,
        y);
    y += 66.0f;

    const float gap = 14.0f;
    const float colW = (width - gap) * 0.5f;
    const float cardH = 198.0f;
    const auto& th = snap.activeThresholds;

    DrawStatCard(
        D2D1::RectF(x, y, x + colW, y + cardH),
        L"HYSTERESIS & DWELL THRESHOLDS",
        Utf8ToWide(snap.activeProfileName),
        kPrimaryCyan,
        {
            {L"Enter Warning",
             FormatPercentW(th.warningUsageRatio * 100.0) + L" for " +
                 std::to_wstring(th.warningDwellTime.count() / 1000) + L"s",
             kAmber},
            {L"Enter Critical",
             FormatPercentW(th.criticalUsageRatio * 100.0) + L" for " +
                 std::to_wstring(th.criticalDwellTime.count() / 1000) + L"s",
             kRed},
            {L"Clear Warning / Critical",
             FormatPercentW(th.clearWarningUsageRatio * 100.0) + L" / " +
                 FormatPercentW(th.clearCriticalUsageRatio * 100.0) + L" (10s)",
             kTertiaryEmerald},
            {L"Low RAM Floor",
             FormatBytesShortW(th.criticalLowSystemRamAvailableBytes) + L" / " +
                 FormatPercentW(th.criticalLowSystemRamAvailableRatio * 100.0),
             kTextPrimary},
            {L"Low Commit Guard", FormatPercentW(th.criticalLowCommitAvailableRatio * 100.0), kTextPrimary},
            {L"Max Telemetry Age", std::to_wstring(th.maxTelemetryAge.count() / 1000) + L"s", kTextSecondary}});

    DrawStatCard(
        D2D1::RectF(x + colW + gap, y, x + width, y + cardH),
        L"SAFETY CONTROLLER & CEILINGS",
        snap.safetyInFallback ? L"Fallback" : L"Nominal",
        snap.safetyInFallback ? kAmber : kTertiaryEmerald,
        {
            {L"Max Single Allocation", FormatBytesShortW(snap.activeSafetyConfig.maxSingleAllocationBytes), kTextPrimary},
            {L"Max Total Managed", FormatBytesShortW(snap.activeSafetyConfig.maxTotalManagedBytes), kTextPrimary},
            {L"Active Managed Bytes", FormatBytesShortW(snap.activeManagedBytes), kPrimaryLight},
            {L"Fence Wait Timeout", std::to_wstring(snap.activeSafetyConfig.fenceWaitTimeout.count()) + L" ms", kTextSecondary},
            {L"DXGI Budget Watchers", std::to_wstring(snap.watchedAdapterEvents) + L" adapters", kTertiaryEmerald},
            {L"SDK DLL", L"unifierRam_sdk.dll (C ABI v1)", kPrimaryLight}});
    y += cardH + 14.0f;

    const float ipcH = 114.0f;
    DrawRoundedCard(D2D1::RectF(x, y, x + width, y + ipcH), kBgCard, kBorderDefault, 8.0f, 1.0f);
    DrawTextLine(
        L"Service Host IPC (\\\\.\\pipe\\unifierRam_telemetry_v1): " + Utf8ToWide(snap.serviceStatus),
        D2D1::RectF(x + 16.0f, y + 14.0f, x + width - 270.0f, y + 36.0f),
        bodyBoldFormat_.Get(),
        snap.serviceConnected ? kTertiaryEmerald : kTextPrimary);

    DrawPillButton(
        "btn_ping_svc",
        D2D1::RectF(x + width - 256.0f, y + 12.0f, x + width - 140.0f, y + 40.0f),
        L"Ping Service",
        false,
        kPrimaryCyan,
        [this]() { controller_.PingServiceAsync(); },
        true);
    DrawPillButton(
        "btn_reset_fb",
        D2D1::RectF(x + width - 132.0f, y + 12.0f, x + width - 16.0f, y + 40.0f),
        L"Clear Fallback",
        snap.safetyInFallback,
        kAmber,
        [this]() { controller_.ResetSafetyFallback(); },
        true);

    DrawTextLine(
        L"Security & Non-Goals: Protected DACL (User + SYSTEM + AppContainer) · PIPE_REJECT_REMOTE_CLIENTS · Caller SID Check · 16 KiB Cap · Allowlist {Ping, GetSnapshot, GetProfile, SetProfile}.\n"
        L"Never converts RAM into fake physical VRAM, never hijacks third-party games, and never modifies WDDM, BIOS, driver, registry, or page-file settings.",
        D2D1::RectF(x + 16.0f, y + 46.0f, x + width - 16.0f, y + 104.0f),
        captionFormat_.Get(),
        kTextSecondary);

    outBottom = y + ipcH + 16.0f;
}

void D2dDashboard::DrawFooterBar(const UiRenderSnapshot& snap, float width, float height) {
    const float top = height - kFooterHeight;
    brush_->SetColor(kBgLowest);
    renderTarget_->FillRectangle(D2D1::RectF(0, top, width, height), brush_.Get());
    brush_->SetColor(kBorderDefault);
    renderTarget_->DrawLine(D2D1::Point2F(0, top), D2D1::Point2F(width, top), brush_.Get(), 1.0f);

    DrawTextLine(
        Utf8ToWide(snap.statusBanner),
        D2D1::RectF(16.0f, top + 5.0f, width - 270.0f, height - 3.0f),
        captionFormat_.Get(),
        kTextSecondary);

    DrawTextLine(
        L"Stitch Fluent Precision  |  unifierRam v0.1.0",
        D2D1::RectF(width - 270.0f, top + 5.0f, width - 16.0f, height - 3.0f),
        monoRightFormat_.Get(),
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
    const float footerTop = height - kFooterHeight;

    renderTarget_->BeginDraw();
    renderTarget_->Clear(kBgCanvas);

    // Clip and render right-hand Task Manager main analytical canvas
    const float mainX = kSidebarWidth + 20.0f;
    const float mainW = std::max(380.0f, width - mainX - 20.0f);
    const float bodyTop = kTopBarHeight + 14.0f;

    renderTarget_->PushAxisAlignedClip(
        D2D1::RectF(kSidebarWidth, kTopBarHeight, width, footerTop),
        D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float contentBottom = bodyTop;
    const float scrolledStart = bodyTop - scrollY_;
    switch (snap.activeSection) {
        case UiSection::SystemRam:
            DrawSystemRamView(snap, mainX, mainW, scrolledStart, contentBottom);
            break;
        case UiSection::AdapterDetail:
            DrawAdapterDetailView(snap, mainX, mainW, scrolledStart, contentBottom);
            break;
        case UiSection::BenchmarkLab:
            DrawBenchmarkView(snap, mainX, mainW, scrolledStart, contentBottom);
            break;
        case UiSection::PolicyAndSafety:
            DrawPolicySafetyView(snap, mainX, mainW, scrolledStart, contentBottom);
            break;
        case UiSection::UnifiedMemory:
        default:
            DrawUnifiedMemoryView(snap, mainX, mainW, scrolledStart, contentBottom);
            break;
    }

    renderTarget_->PopAxisAlignedClip();

    const float totalContentH = (contentBottom + scrollY_) - bodyTop;
    const float visibleH = std::max(1.0f, footerTop - bodyTop);
    maxScrollY_ = std::max(0.0f, totalContentH - visibleH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);

    // Render fixed Task Manager sidebar, top bar, and footer on top
    DrawSidebarRail(snap, height);
    DrawTopBar(snap, width);
    DrawFooterBar(snap, width, height);

    const HRESULT hr = renderTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
    }
}

}  // namespace unifierram::ui
