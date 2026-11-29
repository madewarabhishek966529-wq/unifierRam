#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>

#include "apps/ui/d2d_dashboard.hpp"
#include "apps/ui/ui_state.hpp"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace {

constexpr UINT kMsgRefreshUi = WM_APP + 1;
constexpr UINT_PTR kTimerSmokeExit = 1;
constexpr DWORD kDwmUseImmersiveDarkMode = 20;

struct AppWindowState {
    std::unique_ptr<unifierram::ui::UiController> controller;
    std::unique_ptr<unifierram::ui::D2dDashboard> dashboard;
    UINT dpi{96};
};

struct ComApartmentGuard {
    HRESULT hr{E_FAIL};
    ComApartmentGuard() noexcept : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComApartmentGuard() {
        if (SUCCEEDED(hr)) {
            CoUninitialize();
        }
    }
};

[[nodiscard]] float PxToDip(int px, UINT dpi) noexcept {
    const float scale = (dpi > 0) ? (96.0f / static_cast<float>(dpi)) : 1.0f;
    return static_cast<float>(px) * scale;
}

[[nodiscard]] int ScalePx(int logicalPx, UINT dpi) noexcept {
    return MulDiv(logicalPx, static_cast<int>(dpi), 96);
}

[[nodiscard]] UINT ParseSmokeTestDurationMs() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) {
        return 0;
    }

    UINT smokeMs = 0;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::wstring_view(argv[i]) == L"--smoke-test-ms") {
            const unsigned long parsed = wcstoul(argv[i + 1], nullptr, 10);
            if (parsed > 0) {
                smokeMs = static_cast<UINT>(std::clamp<unsigned long>(parsed, 200, 30000));
            }
        }
    }
    LocalFree(argv);
    return smokeMs;
}

LRESULT CALLBACK MainWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<AppWindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE: {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }

        case WM_CREATE: {
            if (state != nullptr) {
                state->dpi = GetDpiForWindow(hwnd);
                const BOOL dark = TRUE;
                (void)DwmSetWindowAttribute(hwnd, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));
            }
            return 0;
        }

        case WM_DPICHANGED: {
            if (state != nullptr) {
                state->dpi = HIWORD(wParam);
                const auto* suggested = reinterpret_cast<const RECT*>(lParam);
                SetWindowPos(
                    hwnd,
                    nullptr,
                    suggested->left,
                    suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }

        case WM_GETMINMAXINFO: {
            if (state != nullptr) {
                auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
                mmi->ptMinTrackSize.x = ScalePx(920, state->dpi);
                mmi->ptMinTrackSize.y = ScalePx(600, state->dpi);
            }
            return 0;
        }

        case WM_SIZE: {
            if (state != nullptr && state->dashboard) {
                state->dashboard->Resize(LOWORD(lParam), HIWORD(lParam));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            if (state != nullptr && state->dashboard) {
                state->dashboard->Render();
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case kMsgRefreshUi: {
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (state != nullptr && state->dashboard) {
                const float x = PxToDip(GET_X_LPARAM(lParam), state->dpi);
                const float y = PxToDip(GET_Y_LPARAM(lParam), state->dpi);
                if (state->dashboard->HandleMouseMove(x, y)) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            if (state != nullptr && state->dashboard) {
                const float x = PxToDip(GET_X_LPARAM(lParam), state->dpi);
                const float y = PxToDip(GET_Y_LPARAM(lParam), state->dpi);
                if (state->dashboard->HandleClick(x, y)) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (state != nullptr && state->dashboard) {
                const float steps = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) /
                                    static_cast<float>(WHEEL_DELTA);
                state->dashboard->HandleScroll(steps);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_KEYDOWN: {
            if (state != nullptr && state->controller) {
                if (wParam == '1') {
                    state->controller->SetActiveSection(unifierram::ui::UiSection::UnifiedMemory);
                } else if (wParam == '2') {
                    state->controller->SetActiveSection(unifierram::ui::UiSection::SystemRam);
                } else if (wParam == '3') {
                    state->controller->SelectAdapterSection(0);
                } else if (wParam == '4') {
                    state->controller->SetActiveSection(unifierram::ui::UiSection::BenchmarkLab);
                } else if (wParam == '5') {
                    state->controller->SetActiveSection(unifierram::ui::UiSection::PolicyAndSafety);
                } else if (wParam == VK_F5) {
                    state->controller->TriggerImmediateRefresh();
                }
            }
            return 0;
        }

        case WM_TIMER: {
            if (wParam == kTimerSmokeExit) {
                KillTimer(hwnd, kTimerSmokeExit);
                DestroyWindow(hwnd);
            }
            return 0;
        }

        case WM_DESTROY: {
            if (state != nullptr && state->controller) {
                state->controller->Shutdown();
            }
            PostQuitMessage(0);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

}  // namespace

int WINAPI wWinMain(
    HINSTANCE hInstance,
    HINSTANCE /*hPrevInstance*/,
    PWSTR /*pCmdLine*/,
    int nCmdShow) {
    (void)SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ComApartmentGuard comGuard;

    const UINT smokeMs = ParseSmokeTestDurationMs();
    constexpr wchar_t kClassName[] = L"UnifierRamDashboardWindow";

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainWindowProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    if (RegisterClassExW(&wc) == 0) {
        return 1;
    }

    auto state = std::make_unique<AppWindowState>();
    const UINT initialDpi = GetDpiForSystem();
    state->dpi = initialDpi;

    HWND hwnd = CreateWindowExW(
        0,
        kClassName,
        L"unifierRam — Performance",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        ScalePx(1280, initialDpi),
        ScalePx(840, initialDpi),
        nullptr,
        nullptr,
        hInstance,
        state.get());
    if (hwnd == nullptr) {
        return 1;
    }

    state->controller = std::make_unique<unifierram::ui::UiController>([hwnd]() {
        (void)PostMessageW(hwnd, kMsgRefreshUi, 0, 0);
    });
    state->dashboard = std::make_unique<unifierram::ui::D2dDashboard>(hwnd, *state->controller);
    state->controller->Initialize();

    ShowWindow(hwnd, (smokeMs > 0) ? SW_SHOWNOACTIVATE : nCmdShow);
    UpdateWindow(hwnd);

    if (smokeMs > 0) {
        SetTimer(hwnd, kTimerSmokeExit, smokeMs, nullptr);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    state->dashboard.reset();
    state->controller.reset();
    return static_cast<int>(msg.wParam);
}
