#include <windows.h>

#include <atomic>
#include <cstdint>
#include <thread>

#include "soh_plugin_api.h"

namespace {

constexpr wchar_t kOverlayClassName[] = L"SoHModLoaderVisibleNotification";
constexpr wchar_t kOverlayTitle[] = L"SoH Mod Loader Notification";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerIntervalMs = 100;
constexpr ULONGLONG kNotificationDurationMs = 10000;
constexpr int kOverlayWidth = 560;
constexpr int kOverlayHeight = 104;

std::atomic_bool g_running{ false };
std::thread g_overlay_thread;
DWORD g_overlay_thread_id = 0;
HWND g_overlay_window = nullptr;
ULONGLONG g_expiration = 0;

struct WindowSearch {
    DWORD process_id;
    HWND result;
    LONG area;
};

BOOL CALLBACK FindGameWindow(HWND window, LPARAM parameter) {
    auto* search = reinterpret_cast<WindowSearch*>(parameter);
    DWORD window_process_id = 0;
    GetWindowThreadProcessId(window, &window_process_id);
    if (window_process_id != search->process_id || !IsWindowVisible(window) || IsIconic(window)) {
        return TRUE;
    }

    RECT rect{};
    if (!GetWindowRect(window, &rect)) {
        return TRUE;
    }

    const LONG area = (rect.right - rect.left) * (rect.bottom - rect.top);
    if (area > search->area && rect.right > rect.left && rect.bottom > rect.top) {
        search->result = window;
        search->area = area;
    }
    return TRUE;
}

HWND FindGameWindow() {
    WindowSearch search{ GetCurrentProcessId(), nullptr, 0 };
    EnumWindows(&FindGameWindow, reinterpret_cast<LPARAM>(&search));
    return search.result;
}

void PaintOverlay(HWND window) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    if (!dc) {
        return;
    }

    RECT client{};
    GetClientRect(window, &client);

    HBRUSH background = CreateSolidBrush(RGB(22, 28, 40));
    FillRect(dc, &client, background);
    DeleteObject(background);

    HPEN border = CreatePen(PS_SOLID, 2, RGB(90, 170, 255));
    HGDIOBJ old_pen = SelectObject(dc, border);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
    RoundRect(dc, 1, 1, client.right - 1, client.bottom - 1, 14, 14);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(border);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HFONT font = CreateFontW(
        24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HGDIOBJ old_font = SelectObject(dc, font);

    RECT text_rect{ 24, 16, client.right - 24, client.bottom - 16 };
    DrawTextW(
        dc,
        L"Mod externo carregado com sucesso",
        -1,
        &text_rect,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(dc, old_font);
    DeleteObject(font);
    EndPaint(window, &paint);
}

void PositionOverlay(HWND overlay, HWND game_window) {
    RECT game_rect{};
    if (!GetWindowRect(game_window, &game_rect)) {
        ShowWindow(overlay, SW_HIDE);
        return;
    }

    const int x = game_rect.right - kOverlayWidth - 28;
    const int y = game_rect.top + 28;
    SetWindowPos(
        overlay,
        HWND_TOPMOST,
        x,
        y,
        kOverlayWidth,
        kOverlayHeight,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

LRESULT CALLBACK OverlayWindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    switch (message) {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_PAINT:
            PaintOverlay(window);
            return 0;
        case WM_TIMER: {
            if (w_param != kTimerId) {
                break;
            }
            HWND game_window = FindGameWindow();
            if (!game_window || !IsWindow(game_window) || IsIconic(game_window) || GetTickCount64() >= g_expiration) {
                ShowWindow(window, SW_HIDE);
            } else {
                PositionOverlay(window, game_window);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_DESTROY:
            KillTimer(window, kTimerId);
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(window, message, w_param, l_param);
    }

    return DefWindowProcW(window, message, w_param, l_param);
}

void OverlayThreadMain() {
    g_overlay_thread_id = GetCurrentThreadId();

    WNDCLASSW window_class{};
    window_class.lpfnWndProc = &OverlayWindowProc;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = kOverlayClassName;
    RegisterClassW(&window_class);

    g_overlay_window = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        kOverlayClassName,
        kOverlayTitle,
        WS_POPUP,
        0,
        0,
        kOverlayWidth,
        kOverlayHeight,
        nullptr,
        nullptr,
        window_class.hInstance,
        nullptr);

    if (!g_overlay_window) {
        g_running = false;
        return;
    }

    SetWindowRgn(g_overlay_window, CreateRoundRectRgn(0, 0, kOverlayWidth, kOverlayHeight, 14, 14), TRUE);
    SetLayeredWindowAttributes(g_overlay_window, 0, 238, LWA_ALPHA);
    g_expiration = GetTickCount64() + kNotificationDurationMs;
    SetTimer(g_overlay_window, kTimerId, kTimerIntervalMs, nullptr);

    if (HWND game_window = FindGameWindow()) {
        PositionOverlay(g_overlay_window, game_window);
    }
    UpdateWindow(g_overlay_window);

    MSG message{};
    while (g_running && GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    if (g_overlay_window) {
        DestroyWindow(g_overlay_window);
        g_overlay_window = nullptr;
    }
    UnregisterClassW(kOverlayClassName, window_class.hInstance);
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) {
        return false;
    }

    context->log(L"01_VisibleNotification.dll initialized; starting external game overlay.");
    g_running = true;
    g_overlay_thread = std::thread(&OverlayThreadMain);
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    g_running = false;
    if (g_overlay_thread_id != 0) {
        PostThreadMessageW(g_overlay_thread_id, WM_QUIT, 0, 0);
    }
    if (g_overlay_thread.joinable()) {
        g_overlay_thread.join();
    }
    g_overlay_thread_id = 0;
}
