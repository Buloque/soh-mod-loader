#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dxgi.h>
#include <shellscalingapi.h>

#include <array>
#include <atomic>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "soh_plugin_api.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "shcore.lib")

namespace {
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
constexpr SIZE_T kJumpSize = 12;
constexpr UINT kDpiFallback = 96;
std::mutex g_mutex;
std::ofstream g_log;
std::wstring g_log_path;
std::atomic_bool g_running{false};
std::atomic_bool g_present_hook_installed{false};
std::atomic_bool g_window_hook_installed{false};
std::atomic_bool g_stop_watcher{false};
std::thread g_watcher;
void* g_present_target = nullptr;
PresentFn g_original_present = nullptr;
void* g_trampoline = nullptr;
std::array<std::uint8_t, kJumpSize> g_saved_present_bytes{};
HWND g_window = nullptr;
WNDPROC g_original_window_proc = nullptr;
bool g_last_focused = false;
bool g_focus_known = false;
bool g_present_wait_logged = false;
UINT g_last_dpi = 0;
ULONGLONG g_last_dpi_probe = 0;
std::int64_t g_event_sequence = 0;
std::uint64_t g_key_event_count = 0;
std::uint64_t g_char_event_count = 0;
std::uint64_t g_mouse_move_count = 0;
std::uint64_t g_mouse_button_count = 0;
std::uint64_t g_mouse_wheel_count = 0;
std::uint64_t g_raw_input_count = 0;
std::uint64_t g_window_switch_count = 0;
std::array<bool, 256> g_keys_down{};
ULONGLONG g_last_window_switch = 0;
thread_local bool g_in_present = false;
thread_local bool g_in_window_proc = false;

LRESULT CALLBACK WindowProcHook(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
HRESULT STDMETHODCALLTYPE PresentHook(IDXGISwapChain* swap_chain, UINT sync_interval, UINT flags);

std::string JsonEscape(const std::string& value) {
    std::ostringstream out;
    for (const unsigned char ch : value) {
        switch (ch) {
        case '\\': out << "\\\\"; break;
        case '"': out << "\\\""; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default: if (ch < 0x20) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(ch); else out << static_cast<char>(ch);
        }
    }
    return out.str();
}

std::string NowUtc() {
    SYSTEMTIME now{}; GetSystemTime(&now);
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << now.wYear << '-' << std::setw(2) << now.wMonth << '-' << std::setw(2) << now.wDay
        << 'T' << std::setw(2) << now.wHour << ':' << std::setw(2) << now.wMinute << ':' << std::setw(2) << now.wSecond
        << '.' << std::setw(3) << now.wMilliseconds << 'Z';
    return out.str();
}

std::string S(const char* name, const std::string& value) { return std::string("\"") + name + "\":\"" + JsonEscape(value) + "\""; }
std::string U(const char* name, std::uint64_t value) { return std::string("\"") + name + "\":" + std::to_string(value); }
std::string I(const char* name, std::int64_t value) { return std::string("\"") + name + "\":" + std::to_string(value); }
std::string B(const char* name, bool value) { return std::string("\"") + name + "\":" + (value ? "true" : "false"); }

void Log(const std::string& event, const std::string& fields = {}) {
    std::lock_guard lock(g_mutex);
    if (!g_log.is_open()) return;
    g_log << "{\"seq\":" << ++g_event_sequence << ",\"time\":\"" << NowUtc() << "\",\"event\":\"" << JsonEscape(event) << '"';
    if (!fields.empty()) g_log << ',' << fields;
    g_log << "}\n";
    g_log.flush();
}

void RecordPotentiallyStuckKeys(const char* reason) {
    for (std::size_t vk = 0; vk < g_keys_down.size(); ++vk) {
        if (!g_keys_down[vk]) continue;
        Log("stuck_key_candidate", U("vk", vk) + ',' + S("reason", reason));
        g_keys_down[vk] = false;
    }
}

void RecordFocus(bool focused, const char* source) {
    if (!g_focus_known || g_last_focused != focused) {
        g_focus_known = true;
        g_last_focused = focused;
        Log("focus", B("focused", focused) + ',' + S("source", source));
        if (!focused) RecordPotentiallyStuckKeys(source);
    }
}

void OpenLog(const SohPluginContext* context) {
    if (!context || !context->game_directory || !*context->game_directory) return;
    g_log_path = std::wstring(context->game_directory) + L"\\logs\\input-diagnostic\\input-diagnostic.jsonl";
    const auto separator = g_log_path.find_last_of(L'\\');
    const auto parent = g_log_path.substr(0, separator);
    const auto root = parent.substr(0, parent.find_last_of(L'\\'));
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(parent.c_str(), nullptr);
    g_log.open(g_log_path, std::ios::out | std::ios::app);
}

void LogWindowGeometry(const char* reason) {
    if (!g_window || !IsWindow(g_window)) return;
    RECT client{}, window{}; GetClientRect(g_window, &client); GetWindowRect(g_window, &window);
    const UINT dpi = GetDpiForWindow(g_window);
    const UINT system_dpi = GetDpiForSystem();
    const double scale = static_cast<double>(dpi ? dpi : kDpiFallback) / kDpiFallback;
    std::ostringstream f;
    f << S("reason", reason) << ',' << U("hwnd", reinterpret_cast<std::uintptr_t>(g_window)) << ','
      << U("client_width", client.right - client.left) << ',' << U("client_height", client.bottom - client.top) << ','
      << I("window_left", window.left) << ',' << I("window_top", window.top) << ',' << I("window_right", window.right) << ',' << I("window_bottom", window.bottom) << ','
      << U("dpi", dpi ? dpi : kDpiFallback) << ',' << U("system_dpi", system_dpi ? system_dpi : kDpiFallback) << ',' << U("dpi_scale_percent", static_cast<std::uint64_t>(scale * 100.0));
    Log("dpi_probe", f.str());
    g_last_dpi = dpi;
    g_last_dpi_probe = GetTickCount64();
}

void DetachWindow(const char* reason) {
    if (!g_window) return;
    const HWND old_window = g_window;
    const auto current = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(old_window, GWLP_WNDPROC));
    if (current == &WindowProcHook && g_original_window_proc) {
        SetWindowLongPtrW(old_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_original_window_proc));
    } else if (current != g_original_window_proc) {
        Log("window_detach_skipped", U("hwnd", reinterpret_cast<std::uintptr_t>(old_window)) + ',' + S("reason", "another_wndproc_is_active"));
    }
    Log("window_detached", U("hwnd", reinterpret_cast<std::uintptr_t>(old_window)) + ',' + S("reason", reason));
    g_window = nullptr;
    g_original_window_proc = nullptr;
    g_window_hook_installed = false;
}

void AttachWindow(HWND window) {
    if (!window || !IsWindow(window) || window == g_window) return;
    RECT client{};
    if (!GetClientRect(window, &client) || client.right <= client.left || client.bottom <= client.top || IsIconic(window)) {
        Log("window_candidate_rejected", U("hwnd", reinterpret_cast<std::uintptr_t>(window)) + ',' + S("reason", "invalid_or_minimized_client"));
        return;
    }
    const LONG width = client.right - client.left;
    const LONG height = client.bottom - client.top;
    if (width < 320 || height < 200) {
        Log("window_candidate_rejected", U("hwnd", reinterpret_cast<std::uintptr_t>(window)) + ',' +
            I("client_width", width) + ',' + I("client_height", height) + ',' +
            S("reason", "auxiliary_window_too_small"));
        return;
    }
    const HWND foreground = GetForegroundWindow();
    if (!g_window && foreground && foreground != window) {
        Log("window_candidate_rejected", U("hwnd", reinterpret_cast<std::uintptr_t>(window)) + ',' +
            S("reason", "not_foreground_initial_candidate"));
        return;
    }
    if (g_window && foreground != window) {
        // Não troque a janela principal por uma swap chain auxiliar que esteja
        // sendo apresentada em paralelo. Durante Alt-Tab, mantemos a janela
        // atual apenas para observar a perda de foco.
        return;
    }
    if (GetTickCount64() - g_last_window_switch < 250) return;
    if (g_window) DetachWindow("swapchain_window_changed");
    g_window = window;
    g_original_window_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WindowProcHook)));
    if (g_original_window_proc) {
        g_window_hook_installed = true;
        ++g_window_switch_count;
        g_last_window_switch = GetTickCount64();
        Log("window_attached", U("hwnd", reinterpret_cast<std::uintptr_t>(window)));
        LogWindowGeometry("present_attach");
    }
}

void WriteAbsoluteJump(std::uint8_t* address, const void* destination) {
    address[0] = 0x48; address[1] = 0xB8;
    const auto target = reinterpret_cast<std::uint64_t>(destination);
    std::memcpy(address + 2, &target, sizeof(target));
    address[10] = 0xFF; address[11] = 0xE0;
}

bool InstallPresentHook(IDXGISwapChain* swap_chain) {
    auto** vtable = *reinterpret_cast<void***>(swap_chain);
    g_present_target = vtable[8];
    if (!g_present_target) return false;
    std::memcpy(g_saved_present_bytes.data(), g_present_target, kJumpSize);
    g_trampoline = VirtualAlloc(nullptr, kJumpSize * 2, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_trampoline) return false;
    std::memcpy(g_trampoline, g_saved_present_bytes.data(), kJumpSize);
    WriteAbsoluteJump(static_cast<std::uint8_t*>(g_trampoline) + kJumpSize, static_cast<std::uint8_t*>(g_present_target) + kJumpSize);
    g_original_present = reinterpret_cast<PresentFn>(g_trampoline);
    DWORD old_protection = 0;
    if (!VirtualProtect(g_present_target, kJumpSize, PAGE_EXECUTE_READWRITE, &old_protection)) return false;
    WriteAbsoluteJump(static_cast<std::uint8_t*>(g_present_target), &PresentHook);
    FlushInstructionCache(GetCurrentProcess(), g_present_target, kJumpSize);
    VirtualProtect(g_present_target, kJumpSize, old_protection, &old_protection);
    g_present_hook_installed = true;
    return true;
}

LRESULT CALLBACK DummyWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) { return DefWindowProcW(hwnd, msg, wp, lp); }

bool CreateDummyAndInstall() {
    const wchar_t* class_name = L"SoHInputDiagnosticDummyWindow";
    WNDCLASSW wc{}; wc.lpfnWndProc = DummyWindowProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = class_name;
    RegisterClassW(&wc);
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, class_name, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    if (!window) return false;
    DXGI_SWAP_CHAIN_DESC desc{}; desc.BufferCount = 1; desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window; desc.SampleDesc.Count = 1; desc.Windowed = TRUE; desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ID3D11Device* device = nullptr; ID3D11DeviceContext* context = nullptr; IDXGISwapChain* swap_chain = nullptr; D3D_FEATURE_LEVEL level{};
    const HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &desc, &swap_chain, &device, &level, &context);
    const bool installed = SUCCEEDED(hr) && swap_chain && InstallPresentHook(swap_chain);
    if (context) context->Release(); if (device) device->Release(); if (swap_chain) swap_chain->Release();
    DestroyWindow(window); UnregisterClassW(class_name, wc.hInstance);
    Log("present_hook", B("installed", installed) + ',' + U("hresult", static_cast<std::uint32_t>(hr)));
    return installed;
}

void UninstallPresentHook() {
    g_present_hook_installed = false;
    if (g_present_target) {
        DWORD old_protection = 0;
        if (VirtualProtect(g_present_target, kJumpSize, PAGE_EXECUTE_READWRITE, &old_protection)) {
            std::memcpy(g_present_target, g_saved_present_bytes.data(), kJumpSize);
            FlushInstructionCache(GetCurrentProcess(), g_present_target, kJumpSize);
            VirtualProtect(g_present_target, kJumpSize, old_protection, &old_protection);
        }
    }
    if (g_trampoline) VirtualFree(g_trampoline, 0, MEM_RELEASE);
    g_trampoline = nullptr; g_present_target = nullptr; g_original_present = nullptr;
}

void ProbeFocusAndDpi() {
    if (!g_window || !IsWindow(g_window)) return;
    const bool focused = GetForegroundWindow() == g_window;
    RecordFocus(focused, "present_probe");
    const UINT dpi = GetDpiForWindow(g_window);
    if (dpi != g_last_dpi || GetTickCount64() - g_last_dpi_probe > 2000) LogWindowGeometry("periodic");
}

HRESULT STDMETHODCALLTYPE PresentHook(IDXGISwapChain* swap_chain, UINT sync_interval, UINT flags) {
    if (!g_original_present) return E_FAIL;
    if (!g_in_present) {
        g_in_present = true;
        DXGI_SWAP_CHAIN_DESC desc{};
        if (SUCCEEDED(swap_chain->GetDesc(&desc))) AttachWindow(desc.OutputWindow);
        ProbeFocusAndDpi();
        g_in_present = false;
    }
    return g_original_present(swap_chain, sync_interval, flags);
}

void LogDecodedRawInput(HRAWINPUT raw_handle) {
    UINT raw_size = 0;
    if (GetRawInputData(raw_handle, RID_INPUT, nullptr, &raw_size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1) || raw_size == 0) {
        Log("raw_input_error", S("stage", "size_query"));
        return;
    }
    std::vector<std::uint8_t> storage(raw_size);
    UINT received = raw_size;
    if (GetRawInputData(raw_handle, RID_INPUT, storage.data(), &received, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1) || received < sizeof(RAWINPUT)) {
        Log("raw_input_error", S("stage", "decode"));
        return;
    }
    const auto* raw = reinterpret_cast<const RAWINPUT*>(storage.data());
    std::ostringstream fields;
    fields << U("raw_size", received) << ','
           << U("device_type", raw->header.dwType) << ','
           << U("device", reinterpret_cast<std::uintptr_t>(raw->header.hDevice));
    if (raw->header.dwType == RIM_TYPEMOUSE) {
        const auto& mouse = raw->data.mouse;
        fields << ',' << U("mouse_flags", mouse.usFlags)
               << ',' << I("delta_x", mouse.lLastX)
               << ',' << I("delta_y", mouse.lLastY)
               << ',' << U("button_flags", mouse.usButtonFlags)
               << ',' << U("button_data", mouse.usButtonData);
        Log("raw_input_mouse", fields.str());
    } else if (raw->header.dwType == RIM_TYPEKEYBOARD) {
        const auto& keyboard = raw->data.keyboard;
        fields << ',' << U("make_code", keyboard.MakeCode)
               << ',' << U("keyboard_flags", keyboard.Flags)
               << ',' << U("reserved", keyboard.Reserved)
               << ',' << U("vk", keyboard.VKey)
               << ',' << U("message", keyboard.Message);
        Log("raw_input_keyboard", fields.str());
    } else if (raw->header.dwType == RIM_TYPEHID) {
        const auto& hid = raw->data.hid;
        fields << ',' << U("hid_size", hid.dwSizeHid)
               << ',' << U("hid_count", hid.dwCount);
        Log("raw_input_hid", fields.str());
    } else {
        Log("raw_input_other", fields.str());
    }
}

LRESULT CALLBACK WindowProcHook(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_in_window_proc || !g_running) return g_original_window_proc ? CallWindowProcW(g_original_window_proc, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    g_in_window_proc = true;
    const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
    switch (msg) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (wp < g_keys_down.size()) g_keys_down[wp] = true;
        ++g_key_event_count;
        Log(msg == WM_SYSKEYDOWN ? "wm_syskeydown" : "wm_keydown", U("vk", wp) + ',' + U("scan_code", (lp >> 16) & 0xff) + ',' + B("repeat", (lp & 0xffff) != 1) + ',' + B("extended", (lp & (1u << 24)) != 0)); break;
    case WM_KEYUP: case WM_SYSKEYUP:
        if (wp < g_keys_down.size()) g_keys_down[wp] = false;
        ++g_key_event_count;
        Log(msg == WM_SYSKEYUP ? "wm_syskeyup" : "wm_keyup", U("vk", wp) + ',' + U("scan_code", (lp >> 16) & 0xff)); break;
    case WM_CHAR: case WM_SYSCHAR:
        ++g_char_event_count;
        Log(msg == WM_SYSCHAR ? "wm_syschar" : "wm_char", U("codepoint", wp) + ',' + U("repeat_count", lp & 0xffff)); break;
    case WM_MOUSEMOVE:
        ++g_mouse_move_count;
        Log("wm_mousemove", I("x", x) + ',' + I("y", y) + ',' + U("buttons", wp)); break;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        ++g_mouse_button_count;
        Log("wm_mousebutton", S("button", msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ? "left" : msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP ? "right" : "middle") + ',' + B("down", msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN) + ',' + I("x", x) + ',' + I("y", y) + ',' + U("buttons", wp)); break;
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        ++g_mouse_wheel_count;
        Log(msg == WM_MOUSEHWHEEL ? "wm_mousehwheel" : "wm_mousewheel", I("delta", GET_WHEEL_DELTA_WPARAM(wp)) + ',' + I("x", x) + ',' + I("y", y)); break;
    case WM_SETFOCUS: RecordFocus(true, "wm_setfocus"); break;
    case WM_KILLFOCUS: RecordFocus(false, "wm_killfocus"); break;
    case WM_ACTIVATEAPP:
        RecordFocus(wp != 0, "wm_activateapp");
        if (!wp) Log("input_release_boundary", S("reason", "wm_activateapp_false"));
        break;
    case WM_DPICHANGED: {
        const RECT* suggested = reinterpret_cast<const RECT*>(lp);
        Log("wm_dpichanged", U("dpi_x", LOWORD(wp)) + ',' + U("dpi_y", HIWORD(wp)) + ',' + I("suggested_left", suggested ? suggested->left : 0) + ',' + I("suggested_top", suggested ? suggested->top : 0) + ',' + I("suggested_right", suggested ? suggested->right : 0) + ',' + I("suggested_bottom", suggested ? suggested->bottom : 0));
        LogWindowGeometry("wm_dpichanged"); break;
    }
    case WM_SIZE:
        Log("wm_size", U("state", wp) + ',' + U("width", LOWORD(lp)) + ',' + U("height", HIWORD(lp))); LogWindowGeometry("wm_size"); break;
    case WM_WINDOWPOSCHANGED:
        Log("wm_windowposchanged"); LogWindowGeometry("wm_windowposchanged"); break;
    case WM_DISPLAYCHANGE:
        Log("wm_displaychange", U("bits_per_pixel", wp) + ',' + U("width", LOWORD(lp)) + ',' + U("height", HIWORD(lp))); LogWindowGeometry("wm_displaychange"); break;
    case WM_ENTERSIZEMOVE: Log("wm_entersizemove"); break;
    case WM_EXITSIZEMOVE: Log("wm_exitsizemove"); LogWindowGeometry("wm_exitsizemove"); break;
    case WM_INPUT: {
        UINT raw_size = 0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, nullptr, &raw_size, sizeof(RAWINPUTHEADER));
        ++g_raw_input_count;
        Log("wm_input", U("raw_size", raw_size));
        LogDecodedRawInput(reinterpret_cast<HRAWINPUT>(lp));
        break;
    }
    case WM_CAPTURECHANGED: Log("wm_capturechanged"); break;
    case WM_CANCELMODE: Log("wm_cancelmode"); break;
    case WM_DESTROY: Log("window_destroy"); g_window_hook_installed = false; break;
    default: break;
    }
    g_in_window_proc = false;
    return g_original_window_proc ? CallWindowProcW(g_original_window_proc, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) return false;
    OpenLog(context);
    g_focus_known = false;
    g_present_wait_logged = false;
    g_key_event_count = 0;
    g_char_event_count = 0;
    g_mouse_move_count = 0;
    g_mouse_button_count = 0;
    g_mouse_wheel_count = 0;
    g_raw_input_count = 0;
    g_window_switch_count = 0;
    g_keys_down.fill(false);
    g_running = true;
    Log("plugin_start", S("scope", "diagnostic_only") + ',' + S("behavior", "no_game_input_mutation"));
    const bool installed = CreateDummyAndInstall();
    if (installed) {
        g_stop_watcher = false;
        g_watcher = std::thread([] {
            for (int attempt = 0; attempt < 100 && !g_stop_watcher; ++attempt) {
                Sleep(100);
                if (g_window_hook_installed) break;
                if (g_present_hook_installed && !g_present_wait_logged) {
                    g_present_wait_logged = true;
                    Log("present_waiting_for_swapchain");
                }
            }
        });
    }
    context->log(installed ? L"02_InputDiagnostic.dll loaded; logging Win32 input, focus and DPI only." : L"02_InputDiagnostic.dll loaded without IDXGISwapChain::Present hook.");
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    g_running = false;
    g_stop_watcher = true;
    if (g_watcher.joinable()) g_watcher.join();
    RecordPotentiallyStuckKeys("shutdown");
    DetachWindow("shutdown");
    Log("session_summary", U("key_events", g_key_event_count) + ',' + U("char_events", g_char_event_count) + ',' + U("mouse_moves", g_mouse_move_count) + ',' + U("mouse_buttons", g_mouse_button_count) + ',' + U("mouse_wheels", g_mouse_wheel_count) + ',' + U("raw_input", g_raw_input_count) + ',' + U("window_switches", g_window_switch_count));
    Log("plugin_stop");
    UninstallPresentHook();
    std::lock_guard lock(g_mutex);
    if (g_log.is_open()) g_log.close();
}
