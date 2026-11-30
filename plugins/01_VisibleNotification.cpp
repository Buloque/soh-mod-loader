#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <gl/GL.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "soh_plugin_api.h"

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace {

using WglSwapBuffersFn = BOOL(WINAPI*)(HDC);
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);

std::atomic_bool g_enabled{false};
std::atomic_bool g_stop_watcher{false};
WglSwapBuffersFn g_original_swap_buffers = nullptr;
GLuint g_font_base = 0;
ULONGLONG g_show_until = 0;
bool g_notification_started = false;
bool g_dx_notification_started = false;
ULONGLONG g_dx_show_until = 0;
std::thread g_module_watcher;
thread_local bool g_inside_hook = false;
std::mutex g_log_mutex;
std::wofstream g_log_file;
std::wstring g_log_path;
std::atomic_uint64_t g_dx_present_count{0};
std::atomic_uint64_t g_gl_present_count{0};

// Input-probe: somente observa a janela real do jogo e encadeia o WndProc
// original. Nenhum evento é consumido ou convertido em botão virtual nesta
// etapa.
std::mutex g_input_probe_mutex;
HWND g_input_probe_window = nullptr;
WNDPROC g_input_probe_original_wndproc = nullptr;
std::atomic_bool g_input_probe_installed{false};
ULONGLONG g_input_probe_last_move_log = 0;
ULONGLONG g_input_probe_last_async_log = 0;
POINT g_input_probe_last_move{-1, -1};
std::array<SHORT, 12> g_input_probe_async_state{};
bool g_input_probe_async_initialized = false;

std::mutex g_dx_hook_mutex;
std::atomic_bool g_dx_hook_installed{false};
void* g_dx_present_target = nullptr;
PresentFn g_dx_original_present = nullptr;
std::array<std::uint8_t, 12> g_dx_saved_bytes{};
void* g_dx_trampoline = nullptr;

IDXGISwapChain* g_dx_real_swap_chain = nullptr;
ID2D1Factory* g_d2d_factory = nullptr;
IDWriteFactory* g_dwrite_factory = nullptr;
ID2D1RenderTarget* g_d2d_target = nullptr;
ID2D1SolidColorBrush* g_d2d_brush = nullptr;
IDWriteTextFormat* g_dwrite_format = nullptr;
ID3D11Device* g_dx_device = nullptr;
ID3D11DeviceContext* g_dx_context = nullptr;
ID3D11RenderTargetView* g_dx_rtv = nullptr;
ID3D11VertexShader* g_dx_vertex_shader = nullptr;
ID3D11PixelShader* g_dx_pixel_shader = nullptr;
ID3D11PixelShader* g_dx_grip_pixel_shader = nullptr;
ID3D11InputLayout* g_dx_input_layout = nullptr;
ID3D11Buffer* g_dx_vertex_buffer = nullptr;
UINT g_dx_resource_width = 0;
UINT g_dx_resource_height = 0;
DXGI_FORMAT g_dx_resource_format = DXGI_FORMAT_UNKNOWN;
bool g_dx_use_native_fallback = false;
bool g_dx_resource_failure_logged = false;
HWND g_dx_output_window = nullptr;
float g_dx_panel_width = 420.0f;
float g_dx_panel_height = 180.0f;
bool g_dx_panel_resizing = false;
bool g_dx_panel_dragging = false;
bool g_dx_panel_drag_moved = false;
bool g_dx_mouse_was_down = false;
POINT g_dx_resize_start{};
POINT g_dx_drag_start{};
float g_dx_resize_start_width = 420.0f;
float g_dx_resize_start_height = 180.0f;
float g_dx_resize_start_right = 0.0f;
float g_dx_resize_start_top = 28.0f;
float g_dx_drag_start_left = -1.0f;
float g_dx_drag_start_top = 28.0f;
float g_dx_panel_left = -1.0f;
float g_dx_panel_top = 28.0f;
bool g_dx_test_button_on = false;
bool g_dx_slider_dragging = false;
float g_dx_slider_value = 0.5f;

struct DxPanelVertex {
    float x;
    float y;
    float r;
    float g;
    float b;
    float a;
};

BOOL WINAPI HookedWglSwapBuffers(HDC dc);
HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* swap_chain, UINT sync_interval, UINT flags);

void Log(const std::wstring& message) {
    std::lock_guard lock(g_log_mutex);
    if (!g_log_file.is_open()) {
        if (!g_log_path.empty()) {
            g_log_file.open(g_log_path, std::ios::out | std::ios::app);
        } else {
            wchar_t temp_path[MAX_PATH]{};
            const DWORD length = GetTempPathW(static_cast<DWORD>(std::size(temp_path)), temp_path);
            if (length > 0 && length < std::size(temp_path)) {
                g_log_file.open(std::wstring(temp_path) + L"soh-visible-notification.log", std::ios::out | std::ios::app);
            }
        }
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t prefix[64]{};
    swprintf_s(prefix, L"[%04u-%02u-%02u %02u:%02u:%02u.%03u] ", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    if (g_log_file.is_open()) {
        g_log_file << prefix << message << L"\n";
        g_log_file.flush();
    }
    OutputDebugStringW((std::wstring(prefix) + message + L"\n").c_str());
}

void ConfigureLogPath(const SohPluginContext* context) {
    if (!context || !context->game_directory || !*context->game_directory) return;
    const std::wstring game_directory = context->game_directory;
    const std::wstring logs_directory = game_directory + L"\\logs";
    const std::wstring plugin_logs_directory = logs_directory + L"\\visible-notification";
    CreateDirectoryW(logs_directory.c_str(), nullptr);
    CreateDirectoryW(plugin_logs_directory.c_str(), nullptr);
    g_log_path = plugin_logs_directory + L"\\soh-visible-notification.log";
}

void LogHRESULT(const wchar_t* label, HRESULT hr) {
    wchar_t buffer[128]{};
    swprintf_s(buffer, L"%s: HRESULT=0x%08lX", label, static_cast<unsigned long>(hr));
    Log(buffer);
}

std::wstring WindowDescription(HWND window) {
    if (!window || !IsWindow(window)) return L"hwnd=null";
    wchar_t title[256]{};
    wchar_t class_name[256]{};
    GetWindowTextW(window, title, static_cast<int>(std::size(title)));
    GetClassNameW(window, class_name, static_cast<int>(std::size(class_name)));
    return L"hwnd=" + std::to_wstring(reinterpret_cast<std::uintptr_t>(window)) +
           L" title=\"" + title + L"\" class=\"" + class_name + L"\"";
}

void LogInputProbeWindowMetrics(HWND window, UINT backbuffer_width = 0, UINT backbuffer_height = 0) {
    if (!window || !IsWindow(window)) return;
    RECT client{};
    if (!GetClientRect(window, &client)) return;
    const LONG client_width = client.right - client.left;
    const LONG client_height = client.bottom - client.top;
    const UINT dpi = GetDpiForWindow(window);
    wchar_t message[512]{};
    swprintf_s(message, L"INPUT_PROBE metrics %s client=%ldx%ld backbuffer=%ux%u scale=%.4fx%.4f dpi=%u foreground=%s",
                WindowDescription(window).c_str(), client_width, client_height,
                backbuffer_width, backbuffer_height,
                client_width > 0 ? static_cast<double>(backbuffer_width) / client_width : 0.0,
                client_height > 0 ? static_cast<double>(backbuffer_height) / client_height : 0.0,
                dpi, GetForegroundWindow() == window ? L"yes" : L"no");
    Log(message);
}

void LogInputProbeAsyncState() {
    if (!g_input_probe_window || !IsWindow(g_input_probe_window)) return;
    constexpr std::array<int, 12> keys{VK_LBUTTON, VK_RBUTTON, VK_SHIFT, VK_CONTROL, VK_MENU,
                                       'W', 'A', 'S', 'D', VK_SPACE, VK_ESCAPE, VK_RETURN};
    std::array<SHORT, keys.size()> current{};
    bool changed = !g_input_probe_async_initialized;
    for (size_t index = 0; index < keys.size(); ++index) {
        current[index] = GetAsyncKeyState(keys[index]);
        if (g_input_probe_async_initialized &&
            ((current[index] & 0x8000) != (g_input_probe_async_state[index] & 0x8000))) changed = true;
    }
    if (changed) {
        std::wstring message = L"INPUT_PROBE async";
        for (size_t index = 0; index < keys.size(); ++index) {
            message += L" vk=" + std::to_wstring(keys[index]) +
                       L":" + (((current[index] & 0x8000) != 0) ? L"down" : L"up");
        }
        Log(message);
    }
    g_input_probe_async_state = current;
    g_input_probe_async_initialized = true;
}

LRESULT CALLBACK InputProbeWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const ULONGLONG now = GetTickCount64();
    switch (message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        Log(L"INPUT_PROBE key-down message=" + std::to_wstring(message) +
            L" vk=" + std::to_wstring(static_cast<unsigned long long>(wparam)) +
            L" repeat=" + (((lparam & (1LL << 30)) != 0) ? L"yes" : L"no"));
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        Log(L"INPUT_PROBE key-up message=" + std::to_wstring(message) +
            L" vk=" + std::to_wstring(static_cast<unsigned long long>(wparam)));
        break;
    case WM_CHAR:
        Log(L"INPUT_PROBE char code=" + std::to_wstring(static_cast<unsigned long long>(wparam)));
        break;
    case WM_MOUSEMOVE: {
        const POINT point{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        if ((point.x != g_input_probe_last_move.x || point.y != g_input_probe_last_move.y) &&
            (now - g_input_probe_last_move_log >= 100)) {
            Log(L"INPUT_PROBE mouse-move client=" + std::to_wstring(point.x) + L"," + std::to_wstring(point.y));
            g_input_probe_last_move = point;
            g_input_probe_last_move_log = now;
        }
        break;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
        Log(L"INPUT_PROBE mouse-button message=" + std::to_wstring(message) +
            L" client=" + std::to_wstring(static_cast<short>(LOWORD(lparam))) + L"," +
            std::to_wstring(static_cast<short>(HIWORD(lparam))));
        break;
    case WM_MOUSEWHEEL:
        Log(L"INPUT_PROBE mouse-wheel delta=" +
            std::to_wstring(static_cast<short>(HIWORD(wparam))) + L" screen=" +
            std::to_wstring(static_cast<short>(LOWORD(lparam))) + L"," +
            std::to_wstring(static_cast<short>(HIWORD(lparam))));
        break;
    case WM_SETFOCUS:
        Log(L"INPUT_PROBE focus gained");
        break;
    case WM_KILLFOCUS:
        Log(L"INPUT_PROBE focus lost");
        break;
    case WM_ACTIVATEAPP:
        Log(L"INPUT_PROBE activate-app=" + std::wstring(wparam ? L"yes" : L"no"));
        break;
    case WM_SIZE:
        Log(L"INPUT_PROBE WM_SIZE type=" + std::to_wstring(static_cast<unsigned long long>(wparam)) +
            L" client=" + std::to_wstring(LOWORD(lparam)) + L"x" + std::to_wstring(HIWORD(lparam)));
        break;
    case WM_DPICHANGED:
        Log(L"INPUT_PROBE WM_DPICHANGED dpi=" + std::to_wstring(LOWORD(wparam)) +
            L"x" + std::to_wstring(HIWORD(wparam)));
        break;
    default:
        break;
    }

    WNDPROC original = nullptr;
    {
        std::lock_guard lock(g_input_probe_mutex);
        original = g_input_probe_original_wndproc;
    }
    return original ? CallWindowProcW(original, window, message, wparam, lparam)
                    : DefWindowProcW(window, message, wparam, lparam);
}

bool InstallInputProbe(HWND window) {
    if (!window || !IsWindow(window)) return false;
    std::lock_guard lock(g_input_probe_mutex);
    if (g_input_probe_installed && g_input_probe_window == window) return true;
    if (g_input_probe_installed) return false;
    SetLastError(0);
    const auto previous = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&InputProbeWndProc)));
    if (!previous && GetLastError() != 0) {
        Log(L"INPUT_PROBE falha ao subclassificar janela; erro=" + std::to_wstring(GetLastError()));
        return false;
    }
    g_input_probe_window = window;
    g_input_probe_original_wndproc = previous;
    g_input_probe_installed = true;
    Log(L"INPUT_PROBE WndProc instalado: " + WindowDescription(window));
    LogInputProbeWindowMetrics(window);
    return true;
}

void UninstallInputProbe() {
    std::lock_guard lock(g_input_probe_mutex);
    if (!g_input_probe_installed || !g_input_probe_window) return;
    const auto current = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_input_probe_window, GWLP_WNDPROC));
    if (current == &InputProbeWndProc && g_input_probe_original_wndproc) {
        SetWindowLongPtrW(g_input_probe_window, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(g_input_probe_original_wndproc));
        Log(L"INPUT_PROBE WndProc restaurado.");
    } else {
        Log(L"INPUT_PROBE WndProc não foi restaurado porque outro componente o substituiu.");
    }
    g_input_probe_window = nullptr;
    g_input_probe_original_wndproc = nullptr;
    g_input_probe_installed = false;
    g_input_probe_async_initialized = false;
}

void UpdateInputProbe(IDXGISwapChain* swap_chain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (!swap_chain || FAILED(swap_chain->GetDesc(&desc)) || !desc.OutputWindow) return;
    if (!g_input_probe_installed) InstallInputProbe(desc.OutputWindow);
    const auto frame = g_dx_present_count.load();
    const ULONGLONG now = GetTickCount64();
    if ((frame == 1) || (frame % 300) == 0) {
        LogInputProbeWindowMetrics(desc.OutputWindow, desc.BufferDesc.Width, desc.BufferDesc.Height);
    }
    if (now - g_input_probe_last_async_log >= 100) {
        LogInputProbeAsyncState();
        g_input_probe_last_async_log = now;
    }
}

bool PatchModuleImports(HMODULE module, bool install) {
    if (!module || !g_original_swap_buffers) return false;
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress) return false;

    auto* imports = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
    bool patched = false;
    for (; imports->Name != 0; ++imports) {
        const char* library = reinterpret_cast<const char*>(base + imports->Name);
        if (_stricmp(library, "opengl32.dll") != 0) continue;
        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imports->FirstThunk);
        for (; thunk->u1.Function != 0; ++thunk) {
            auto* slot = reinterpret_cast<std::uintptr_t*>(&thunk->u1.Function);
            const auto current = *slot;
            const auto original = reinterpret_cast<std::uintptr_t>(g_original_swap_buffers);
            const auto hook = reinterpret_cast<std::uintptr_t>(&HookedWglSwapBuffers);
            const auto replacement = install ? hook : original;
            if ((install && current != original) || (!install && current != hook)) continue;
            DWORD old_protection = 0;
            if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old_protection)) continue;
            *slot = replacement;
            FlushInstructionCache(GetCurrentProcess(), slot, sizeof(*slot));
            VirtualProtect(slot, sizeof(*slot), old_protection, &old_protection);
            patched = true;
        }
    }
    return patched;
}

bool PatchAllLoadedModules(bool install) {
    HMODULE modules[1024]{};
    DWORD bytes_needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes_needed)) return false;
    const DWORD count = (std::min)(static_cast<DWORD>(bytes_needed / sizeof(HMODULE)), static_cast<DWORD>(std::size(modules)));
    bool patched = false;
    for (DWORD index = 0; index < count; ++index) patched = PatchModuleImports(modules[index], install) || patched;
    return patched;
}

void WatchForLateLoadedModules() {
    for (int attempt = 0; attempt < 100 && !g_stop_watcher; ++attempt) {
        if (PatchAllLoadedModules(true)) g_enabled = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void EnsureFont(HDC dc) {
    if (g_font_base != 0 || !dc || !wglGetCurrentContext()) return;
    g_font_base = glGenLists(96);
    if (!g_font_base) return;
    HFONT font = CreateFontW(24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (!font) { glDeleteLists(g_font_base, 96); g_font_base = 0; return; }
    HGDIOBJ previous = SelectObject(dc, font);
    if (!wglUseFontBitmapsW(dc, 32, 96, g_font_base)) { glDeleteLists(g_font_base, 96); g_font_base = 0; }
    SelectObject(dc, previous);
    DeleteObject(font);
}

void DrawNotification(HDC dc) {
    if (!wglGetCurrentContext()) return;
    GLint viewport[4]{};
    glGetIntegerv(GL_VIEWPORT, viewport);
    const float width = static_cast<float>(viewport[2]);
    const float height = static_cast<float>(viewport[3]);
    if (width <= 0.0f || height <= 0.0f) return;
    EnsureFont(dc);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const float left = width - 590.0f, top = 28.0f, right = width - 28.0f, bottom = top + 82.0f;
    glColor4f(0.08f, 0.11f, 0.17f, 0.92f); glBegin(GL_QUADS);
    glVertex2f(left, top); glVertex2f(right, top); glVertex2f(right, bottom); glVertex2f(left, bottom); glEnd();
    glColor4f(0.35f, 0.67f, 1.0f, 1.0f); glLineWidth(2.0f); glBegin(GL_LINE_LOOP);
    glVertex2f(left, top); glVertex2f(right, top); glVertex2f(right, bottom); glVertex2f(left, bottom); glEnd();
    if (g_font_base != 0) {
        constexpr char text[] = "Mod externo carregado com sucesso";
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f); glRasterPos2f(left + 30.0f, top + 50.0f);
        glListBase(g_font_base - 32); glCallLists(static_cast<GLsizei>(std::strlen(text)), GL_UNSIGNED_BYTE, text);
    }
    glMatrixMode(GL_MODELVIEW); glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glPopAttrib();
}

void ReleaseDxResources() {
    if (g_d2d_target) { g_d2d_target->Release(); g_d2d_target = nullptr; }
    if (g_d2d_brush) { g_d2d_brush->Release(); g_d2d_brush = nullptr; }
    if (g_dwrite_format) { g_dwrite_format->Release(); g_dwrite_format = nullptr; }
    if (g_dwrite_factory) { g_dwrite_factory->Release(); g_dwrite_factory = nullptr; }
    if (g_d2d_factory) { g_d2d_factory->Release(); g_d2d_factory = nullptr; }
    if (g_dx_vertex_buffer) { g_dx_vertex_buffer->Release(); g_dx_vertex_buffer = nullptr; }
    if (g_dx_input_layout) { g_dx_input_layout->Release(); g_dx_input_layout = nullptr; }
    if (g_dx_pixel_shader) { g_dx_pixel_shader->Release(); g_dx_pixel_shader = nullptr; }
    if (g_dx_grip_pixel_shader) { g_dx_grip_pixel_shader->Release(); g_dx_grip_pixel_shader = nullptr; }
    if (g_dx_vertex_shader) { g_dx_vertex_shader->Release(); g_dx_vertex_shader = nullptr; }
    if (g_dx_rtv) { g_dx_rtv->Release(); g_dx_rtv = nullptr; }
    if (g_dx_context) { g_dx_context->Release(); g_dx_context = nullptr; }
    if (g_dx_device) { g_dx_device->Release(); g_dx_device = nullptr; }
    if (g_dx_real_swap_chain) { g_dx_real_swap_chain->Release(); g_dx_real_swap_chain = nullptr; }
    g_dx_resource_width = 0;
    g_dx_resource_height = 0;
    g_dx_resource_format = DXGI_FORMAT_UNKNOWN;
    g_dx_use_native_fallback = false;
}

bool CompileDxShader(const char* source, const char* entry, const char* target, ID3DBlob** blob) {
    ID3DBlob* errors = nullptr;
    const HRESULT hr = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, entry, target,
                                  D3DCOMPILE_ENABLE_STRICTNESS, 0, blob, &errors);
    if (FAILED(hr)) {
        LogHRESULT(L"DX11: D3DCompile shader", hr);
        if (errors) errors->Release();
        return false;
    }
    if (errors) errors->Release();
    return true;
}

bool EnsureDx11Resources(IDXGISwapChain* swap_chain) {
    HRESULT hr = swap_chain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_dx_device));
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: IDXGISwapChain::GetDevice", hr); g_dx_resource_failure_logged = true; }
        return false;
    }
    g_dx_device->GetImmediateContext(&g_dx_context);

    ID3D11Texture2D* back_buffer = nullptr;
    hr = swap_chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back_buffer));
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: GetBuffer ID3D11Texture2D", hr); g_dx_resource_failure_logged = true; }
        return false;
    }
    hr = g_dx_device->CreateRenderTargetView(back_buffer, nullptr, &g_dx_rtv);
    back_buffer->Release();
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: CreateRenderTargetView", hr); g_dx_resource_failure_logged = true; }
        return false;
    }

    constexpr char vertex_source[] =
        "struct VS_IN { float2 position : POSITION; float4 color : COLOR; };"
        "struct VS_OUT { float4 position : SV_POSITION; float4 color : COLOR; };"
        "VS_OUT main(VS_IN input) { VS_OUT output; output.position = float4(input.position, 0.0, 1.0); output.color = input.color; return output; }";
    constexpr char pixel_source[] =
        "struct PS_IN { float4 position : SV_POSITION; float4 color : COLOR; };"
        "float4 main(PS_IN input) : SV_TARGET { return input.color; }";
    constexpr char grip_pixel_source[] =
        "struct PS_IN { float4 position : SV_POSITION; float4 color : COLOR; };"
        "float4 main(PS_IN input) : SV_TARGET { return input.color; }";
    ID3DBlob* vertex_blob = nullptr;
    ID3DBlob* pixel_blob = nullptr;
    ID3DBlob* grip_pixel_blob = nullptr;
    if (!CompileDxShader(vertex_source, "main", "vs_4_0", &vertex_blob) ||
        !CompileDxShader(pixel_source, "main", "ps_4_0", &pixel_blob) ||
        !CompileDxShader(grip_pixel_source, "main", "ps_4_0", &grip_pixel_blob)) {
        if (vertex_blob) vertex_blob->Release();
        if (pixel_blob) pixel_blob->Release();
        if (grip_pixel_blob) grip_pixel_blob->Release();
        return false;
    }
    hr = g_dx_device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, &g_dx_vertex_shader);
    if (SUCCEEDED(hr)) hr = g_dx_device->CreatePixelShader(pixel_blob->GetBufferPointer(), pixel_blob->GetBufferSize(), nullptr, &g_dx_pixel_shader);
    if (SUCCEEDED(hr)) hr = g_dx_device->CreatePixelShader(grip_pixel_blob->GetBufferPointer(), grip_pixel_blob->GetBufferSize(), nullptr, &g_dx_grip_pixel_shader);
    const D3D11_INPUT_ELEMENT_DESC input_desc[]{{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                 {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    if (SUCCEEDED(hr)) hr = g_dx_device->CreateInputLayout(input_desc, 2, vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), &g_dx_input_layout);
    vertex_blob->Release();
    pixel_blob->Release();
    grip_pixel_blob->Release();
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: CreateShaders/InputLayout", hr); g_dx_resource_failure_logged = true; }
        return false;
    }

    const D3D11_BUFFER_DESC buffer_desc{sizeof(DxPanelVertex) * 8192, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER,
                                        D3D11_CPU_ACCESS_WRITE, 0, 0};
    hr = g_dx_device->CreateBuffer(&buffer_desc, nullptr, &g_dx_vertex_buffer);
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: CreateBuffer panel", hr); g_dx_resource_failure_logged = true; }
        return false;
    }
    return true;
}

bool EnsureD2DResources(IDXGISwapChain* swap_chain, const DXGI_SWAP_CHAIN_DESC& desc) {
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2d_factory);
    if (FAILED(hr)) { if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: D2D1CreateFactory", hr); g_dx_resource_failure_logged = true; } return false; }
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&g_dwrite_factory));
    if (SUCCEEDED(hr)) hr = g_dwrite_factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 24.0f, L"pt-BR", &g_dwrite_format);
    IDXGISurface* surface = nullptr;
    if (SUCCEEDED(hr)) hr = swap_chain->GetBuffer(0, __uuidof(IDXGISurface), reinterpret_cast<void**>(&surface));
    if (SUCCEEDED(hr)) {
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(desc.BufferDesc.Format, D2D1_ALPHA_MODE_IGNORE));
        hr = g_d2d_factory->CreateDxgiSurfaceRenderTarget(surface, &props, &g_d2d_target);
        surface->Release();
        surface = nullptr;
    }
    if (SUCCEEDED(hr)) hr = g_d2d_target->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.11f, 0.17f, 0.92f), &g_d2d_brush);
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: D2D resource creation", hr); g_dx_resource_failure_logged = true; }
        if (surface) surface->Release();
        if (g_d2d_target) { g_d2d_target->Release(); g_d2d_target = nullptr; }
        return false;
    }
    return true;
}

bool EnsureDxResources(IDXGISwapChain* swap_chain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    HRESULT hr = swap_chain->GetDesc(&desc);
    if (FAILED(hr) || desc.BufferDesc.Width == 0 || desc.BufferDesc.Height == 0) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: IDXGISwapChain::GetDesc", hr); g_dx_resource_failure_logged = true; }
        return false;
    }
    if (g_dx_real_swap_chain != swap_chain || g_dx_resource_width != desc.BufferDesc.Width ||
        g_dx_resource_height != desc.BufferDesc.Height || g_dx_resource_format != desc.BufferDesc.Format) {
        ReleaseDxResources();
        g_dx_resource_failure_logged = false;
        g_dx_real_swap_chain = swap_chain;
        g_dx_real_swap_chain->AddRef();
        g_dx_output_window = desc.OutputWindow;
        Log(L"DX11: swap chain format=" + std::to_wstring(static_cast<unsigned long>(desc.BufferDesc.Format)));
        if (!EnsureDx11Resources(swap_chain)) { ReleaseDxResources(); return false; }
        g_dx_resource_width = desc.BufferDesc.Width;
        g_dx_resource_height = desc.BufferDesc.Height;
        g_dx_resource_format = desc.BufferDesc.Format;
        g_dx_use_native_fallback = desc.BufferDesc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
        if (!g_dx_use_native_fallback) {
            if (!EnsureD2DResources(swap_chain, desc)) {
                Log(L"DX11: D2D indisponível; usando painel nativo DX11.");
                g_dx_use_native_fallback = true;
            }
        } else {
            Log(L"DX11: R8G8B8A8_UNORM detectado; usando fallback nativo DX11.");
        }
    }
    return g_dx_rtv && g_dx_context && (g_dx_use_native_fallback || g_d2d_target);
}

void UpdateDxPanelInteraction(float width, float height, float& left, float& top, float& right, float& bottom) {
    if (!g_dx_output_window || !IsWindow(g_dx_output_window)) return;
    POINT cursor{};
    if (!GetCursorPos(&cursor) || !ScreenToClient(g_dx_output_window, &cursor)) return;
    RECT client_rect{};
    if (!GetClientRect(g_dx_output_window, &client_rect)) return;
    const float client_width = static_cast<float>(client_rect.right - client_rect.left);
    const float client_height = static_cast<float>(client_rect.bottom - client_rect.top);
    if (client_width <= 0.0f || client_height <= 0.0f) return;
    // O backbuffer pode estar em pixels físicos enquanto o mouse está em
    // pixels lógicos (DPI scaling). Converta antes de comparar com o painel.
    cursor.x = static_cast<LONG>(static_cast<float>(cursor.x) * width / client_width);
    cursor.y = static_cast<LONG>(static_cast<float>(cursor.y) * height / client_height);
    const bool mouse_down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool pressed = mouse_down && !g_dx_mouse_was_down;
    const bool inside = cursor.x >= left && cursor.x <= right && cursor.y >= top && cursor.y <= bottom;
    const bool on_resize_grip = cursor.x >= left - 18.0f && cursor.x <= left + 24.0f &&
                                cursor.y >= bottom - 18.0f && cursor.y <= bottom + 24.0f;
    const float button_left = left + 16.0f, button_top = top + 42.0f;
    const float button_right = button_left + 112.0f, button_bottom = button_top + 26.0f;
    const float slider_left = left + 16.0f, slider_right = right - 16.0f;
    const float slider_top = top + 105.0f, slider_bottom = slider_top + 22.0f;
    const bool on_button = cursor.x >= button_left && cursor.x <= button_right &&
                           cursor.y >= button_top && cursor.y <= button_bottom;
    const bool on_slider = cursor.x >= slider_left && cursor.x <= slider_right &&
                           cursor.y >= slider_top - 10.0f && cursor.y <= slider_bottom + 10.0f;
    if (pressed && on_resize_grip) {
        g_dx_panel_resizing = true;
        g_dx_panel_dragging = false;
        g_dx_resize_start = cursor;
        g_dx_resize_start_width = g_dx_panel_width;
        g_dx_resize_start_height = g_dx_panel_height;
        g_dx_resize_start_right = right;
        g_dx_resize_start_top = top;
    } else if (pressed && on_button) {
        g_dx_test_button_on = !g_dx_test_button_on;
    } else if (pressed && on_slider) {
        g_dx_slider_dragging = true;
        g_dx_slider_value = (std::max)(0.0f, (std::min)(1.0f,
            (static_cast<float>(cursor.x) - slider_left) / (slider_right - slider_left)));
    } else if (pressed && inside) {
        g_dx_panel_dragging = true;
        g_dx_panel_drag_moved = false;
        g_dx_drag_start = cursor;
        g_dx_drag_start_left = left;
        g_dx_drag_start_top = top;
    }
    if (g_dx_slider_dragging) {
        if (mouse_down) {
            g_dx_slider_value = (std::max)(0.0f, (std::min)(1.0f,
                (static_cast<float>(cursor.x) - slider_left) / (slider_right - slider_left)));
        } else {
            g_dx_slider_dragging = false;
        }
    }
    if (g_dx_panel_resizing) {
        if (mouse_down) {
            g_dx_panel_width = (std::max)(180.0f, g_dx_resize_start_width +
                static_cast<float>(g_dx_resize_start.x - cursor.x));
            g_dx_panel_height = (std::max)(60.0f, g_dx_resize_start_height +
                static_cast<float>(cursor.y - g_dx_resize_start.y));
            g_dx_panel_width = (std::min)(g_dx_panel_width, (std::max)(180.0f, width - 56.0f));
            g_dx_panel_height = (std::min)(g_dx_panel_height, (std::max)(60.0f, height - 40.0f));
            // A alça fica no canto inferior esquerdo: o lado direito e o
            // topo permanecem fixos enquanto somente esquerda/baixo mudam.
            g_dx_panel_left = g_dx_resize_start_right - g_dx_panel_width;
            g_dx_panel_top = g_dx_resize_start_top;
        } else {
            g_dx_panel_resizing = false;
        }
    } else if (g_dx_panel_dragging) {
        if (mouse_down) {
            const float dx = static_cast<float>(cursor.x - g_dx_drag_start.x);
            const float dy = static_cast<float>(cursor.y - g_dx_drag_start.y);
            if ((std::abs)(dx) > 4.0f || (std::abs)(dy) > 4.0f) g_dx_panel_drag_moved = true;
            if (g_dx_panel_drag_moved) {
                g_dx_panel_left = (std::max)(0.0f, (std::min)(width - g_dx_panel_width,
                    g_dx_drag_start_left + dx));
                g_dx_panel_top = (std::max)(0.0f, (std::min)(height - g_dx_panel_height,
                    g_dx_drag_start_top + dy));
            }
        } else {
            if (!g_dx_panel_drag_moved) {
                // Clique no painel alterna entre o modo compacto e o expandido.
                const bool compact = g_dx_panel_width <= 440.0f && g_dx_panel_height <= 190.0f;
                g_dx_panel_width = compact ? 600.0f : 420.0f;
                g_dx_panel_height = compact ? 240.0f : 180.0f;
            }
            g_dx_panel_dragging = false;
        }
    }
    left = (std::max)(0.0f, (std::min)(width - g_dx_panel_width,
        g_dx_panel_left >= 0.0f ? g_dx_panel_left : left));
    top = (std::max)(0.0f, (std::min)(height - g_dx_panel_height,
        g_dx_panel_top));
    right = left + g_dx_panel_width;
    bottom = top + g_dx_panel_height;
    g_dx_panel_left = left;
    g_dx_panel_top = top;
    g_dx_mouse_was_down = mouse_down;
}

std::array<std::uint8_t, 7> DxGlyph(char c) {
    switch (c) {
    case 'A': return {14,17,17,31,17,17,17}; case 'B': return {30,17,17,30,17,17,30};
    case 'C': return {14,17,16,16,16,17,14}; case 'D': return {30,17,17,17,17,17,30};
    case 'E': return {31,16,16,30,16,16,31}; case 'F': return {31,16,16,30,16,16,16};
    case 'G': return {14,17,16,23,17,17,14}; case 'H': return {17,17,17,31,17,17,17};
    case 'I': return {31,4,4,4,4,4,31}; case 'J': return {7,2,2,2,18,18,12};
    case 'K': return {17,18,20,24,20,18,17}; case 'L': return {16,16,16,16,16,16,31};
    case 'M': return {17,27,21,21,17,17,17}; case 'N': return {17,25,21,19,17,17,17};
    case 'O': return {14,17,17,17,17,17,14}; case 'P': return {30,17,17,30,16,16,16};
    case 'Q': return {14,17,17,17,21,18,13}; case 'R': return {30,17,17,30,20,18,17};
    case 'S': return {15,16,16,14,1,1,30}; case 'T': return {31,4,4,4,4,4,4};
    case 'U': return {17,17,17,17,17,17,14}; case 'V': return {17,17,17,17,17,10,4};
    case 'W': return {17,17,17,21,21,27,17}; case 'X': return {17,17,10,4,10,17,17};
    case 'Y': return {17,17,10,4,4,4,4}; case 'Z': return {31,1,2,4,8,16,31};
    case '0': return {14,17,19,21,25,17,14}; case '1': return {4,12,4,4,4,4,14};
    case '2': return {14,17,1,2,4,8,31}; case '3': return {30,1,1,14,1,1,30};
    case '4': return {2,6,10,18,31,2,2}; case '5': return {31,16,16,30,1,1,30};
    case '6': return {14,16,16,30,17,17,14}; case '7': return {31,1,2,4,8,8,8};
    case '8': return {14,17,17,14,17,17,14}; case '9': return {14,17,17,15,1,1,14};
    case ':': return {0,4,4,0,4,4,0}; case '%': return {25,26,4,8,11,19,0};
    case '-': return {0,0,0,31,0,0,0}; case '.': return {0,0,0,0,0,6,6};
    default: return {0,0,0,0,0,0,0};
    }
}

void AppendDxRect(std::vector<DxPanelVertex>& out, float x0, float y0, float x1, float y1,
                  float width, float height, float r, float g, float b, float a) {
    const float l = x0 / width * 2.0f - 1.0f, rr = x1 / width * 2.0f - 1.0f;
    const float t = 1.0f - y0 / height * 2.0f, bb = 1.0f - y1 / height * 2.0f;
    const DxPanelVertex v{0, 0, r, g, b, a};
    out.push_back({l, t, v.r, v.g, v.b, v.a}); out.push_back({rr, t, v.r, v.g, v.b, v.a});
    out.push_back({rr, bb, v.r, v.g, v.b, v.a}); out.push_back({l, t, v.r, v.g, v.b, v.a});
    out.push_back({rr, bb, v.r, v.g, v.b, v.a}); out.push_back({l, bb, v.r, v.g, v.b, v.a});
}

void AppendDxText(std::vector<DxPanelVertex>& out, const std::string& text, float x, float y,
                  float scale, float width, float height, float r, float g, float b, float a) {
    float cursor = x;
    for (const char c : text) {
        const auto rows = DxGlyph(c);
        for (int row = 0; row < 7; ++row) for (int col = 0; col < 5; ++col)
            if (rows[row] & (1 << (4 - col)))
                AppendDxRect(out, cursor + col * scale, y + row * scale,
                             cursor + (col + 1) * scale, y + (row + 1) * scale,
                             width, height, r, g, b, a);
        cursor += 6.0f * scale;
    }
}

void DrawDx11Panel(IDXGISwapChain* swap_chain) {
    if (!EnsureDxResources(swap_chain) || !g_dx_use_native_fallback) return;
    const float width = static_cast<float>(g_dx_resource_width), height = static_cast<float>(g_dx_resource_height);
    const float panel_width = (std::min)(g_dx_panel_width, width);
    float left = g_dx_panel_left >= 0.0f ? g_dx_panel_left : (std::max)(0.0f, width - 28.0f - panel_width);
    float top = g_dx_panel_top;
    float right = left + panel_width;
    float bottom = (std::min)(height, top + g_dx_panel_height);
    UpdateDxPanelInteraction(width, height, left, top, right, bottom);
    std::vector<DxPanelVertex> vertices;
    vertices.reserve(2048);
    AppendDxRect(vertices, left, top, right, bottom, width, height, 0.03f, 0.08f, 0.20f, 0.96f);
    AppendDxText(vertices, "SOH MOD DX11", left + 16.0f, top + 14.0f, 2.0f,
                 width, height, 0.78f, 0.90f, 1.0f, 1.0f);
    const float button_left = left + 16.0f, button_top = top + 42.0f;
    AppendDxRect(vertices, button_left, button_top, button_left + 112.0f, button_top + 26.0f,
                 width, height, g_dx_test_button_on ? 0.12f : 0.16f,
                 g_dx_test_button_on ? 0.65f : 0.24f, 0.28f, 1.0f);
    AppendDxText(vertices, g_dx_test_button_on ? "ON" : "TEST", button_left + 12.0f,
                 button_top + 7.0f, 2.0f, width, height, 1.0f, 1.0f, 1.0f, 1.0f);
    const float slider_left = left + 16.0f, slider_right = right - 16.0f;
    const float slider_top = top + 105.0f;
    AppendDxText(vertices, "SLIDER", slider_left, top + 84.0f, 2.0f,
                 width, height, 0.70f, 0.82f, 0.95f, 1.0f);
    AppendDxRect(vertices, slider_left, slider_top, slider_right, slider_top + 10.0f,
                 width, height, 0.18f, 0.24f, 0.36f, 1.0f);
    const float knob_x = slider_left + (slider_right - slider_left) * g_dx_slider_value;
    AppendDxRect(vertices, knob_x - 6.0f, slider_top - 5.0f, knob_x + 6.0f, slider_top + 15.0f,
                 width, height, 0.35f, 0.72f, 1.0f, 1.0f);
    const auto slider_percent = static_cast<int>(g_dx_slider_value * 100.0f + 0.5f);
    AppendDxText(vertices, "VALUE " + std::to_string(slider_percent) + "%", slider_right - 110.0f,
                 top + 84.0f, 2.0f, width, height, 0.70f, 0.82f, 0.95f, 1.0f);
    AppendDxText(vertices, "DEBUG FPS " + std::to_string(g_dx_present_count.load() % 100000),
                 left + 16.0f, top + 140.0f, 2.0f, width, height, 0.55f, 0.72f, 0.90f, 1.0f);
    const float grip = (std::min)(18.0f, (std::min)(right - left, bottom - top));
    AppendDxRect(vertices, left, bottom - grip, left + grip, bottom,
                 width, height, 0.78f, 0.90f, 1.0f, 1.0f);

    // Present pode retornar ao código do jogo no mesmo contexto imediato. Não
    // deixar o pipeline do painel vazar para o próximo frame do SoH.
    ID3D11RenderTargetView* old_rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* old_dsv = nullptr;
    g_dx_context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, old_rtvs, &old_dsv);
    ID3D11InputLayout* old_layout = nullptr;
    ID3D11Buffer* old_vertex_buffer = nullptr;
    UINT old_stride = 0, old_offset = 0;
    D3D11_PRIMITIVE_TOPOLOGY old_topology{};
    g_dx_context->IAGetInputLayout(&old_layout);
    g_dx_context->IAGetVertexBuffers(0, 1, &old_vertex_buffer, &old_stride, &old_offset);
    g_dx_context->IAGetPrimitiveTopology(&old_topology);
    ID3D11VertexShader* old_vs = nullptr;
    ID3D11PixelShader* old_ps = nullptr;
    g_dx_context->VSGetShader(&old_vs, nullptr, nullptr);
    g_dx_context->PSGetShader(&old_ps, nullptr, nullptr);
    ID3D11BlendState* old_blend = nullptr;
    FLOAT old_blend_factor[4]{};
    UINT old_sample_mask = 0;
    g_dx_context->OMGetBlendState(&old_blend, old_blend_factor, &old_sample_mask);
    ID3D11DepthStencilState* old_depth_stencil = nullptr;
    UINT old_stencil_ref = 0;
    g_dx_context->OMGetDepthStencilState(&old_depth_stencil, &old_stencil_ref);
    ID3D11RasterizerState* old_rasterizer = nullptr;
    g_dx_context->RSGetState(&old_rasterizer);
    D3D11_VIEWPORT old_viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    UINT viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    g_dx_context->RSGetViewports(&viewport_count, old_viewports);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    HRESULT hr = g_dx_context->Map(g_dx_vertex_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (SUCCEEDED(hr)) {
        std::memcpy(mapped.pData, vertices.data(), vertices.size() * sizeof(DxPanelVertex));
        g_dx_context->Unmap(g_dx_vertex_buffer, 0);
        const UINT stride = sizeof(DxPanelVertex), offset = 0;
        g_dx_context->OMSetRenderTargets(1, &g_dx_rtv, nullptr);
        g_dx_context->IASetInputLayout(g_dx_input_layout);
        g_dx_context->IASetVertexBuffers(0, 1, &g_dx_vertex_buffer, &stride, &offset);
        g_dx_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_dx_context->VSSetShader(g_dx_vertex_shader, nullptr, 0);
        g_dx_context->PSSetShader(g_dx_pixel_shader, nullptr, 0);
        g_dx_context->Draw(static_cast<UINT>(vertices.size()), 0);
    } else if (!g_dx_resource_failure_logged) {
        LogHRESULT(L"DX11: Map panel vertex buffer", hr);
        g_dx_resource_failure_logged = true;
    }

    g_dx_context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, old_rtvs, old_dsv);
    g_dx_context->IASetInputLayout(old_layout);
    g_dx_context->IASetVertexBuffers(0, 1, &old_vertex_buffer, &old_stride, &old_offset);
    g_dx_context->IASetPrimitiveTopology(old_topology);
    g_dx_context->VSSetShader(old_vs, nullptr, 0);
    g_dx_context->PSSetShader(old_ps, nullptr, 0);
    g_dx_context->OMSetBlendState(old_blend, old_blend_factor, old_sample_mask);
    g_dx_context->OMSetDepthStencilState(old_depth_stencil, old_stencil_ref);
    g_dx_context->RSSetState(old_rasterizer);
    if (viewport_count) g_dx_context->RSSetViewports(viewport_count, old_viewports);
    if (old_rasterizer) old_rasterizer->Release();
    if (old_depth_stencil) old_depth_stencil->Release();
    if (old_blend) old_blend->Release();
    if (old_ps) old_ps->Release();
    if (old_vs) old_vs->Release();
    if (old_vertex_buffer) old_vertex_buffer->Release();
    if (old_layout) old_layout->Release();
    if (old_dsv) old_dsv->Release();
    for (auto* old_rtv : old_rtvs) if (old_rtv) old_rtv->Release();
}

void DrawDxNotification(IDXGISwapChain* swap_chain) {
    if (!EnsureDxResources(swap_chain)) return;
    if (g_dx_use_native_fallback) { DrawDx11Panel(swap_chain); return; }
    const float width = static_cast<float>(g_dx_resource_width), height = static_cast<float>(g_dx_resource_height);
    const D2D1_RECT_F panel{(std::max)(0.0f, width - 590.0f), 28.0f, width - 28.0f, (std::min)(height, 110.0f)};
    g_d2d_target->BeginDraw();
    g_d2d_target->FillRectangle(panel, g_d2d_brush);
    g_d2d_brush->SetColor(D2D1::ColorF(0.35f, 0.67f, 1.0f, 1.0f));
    g_d2d_target->DrawRectangle(panel, g_d2d_brush, 2.0f);
    g_d2d_brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    g_d2d_target->DrawText(L"Mod externo carregado com sucesso", 32, g_dwrite_format,
                           D2D1::RectF(panel.left + 30.0f, panel.top + 22.0f, panel.right - 20.0f, panel.bottom), g_d2d_brush);
    const HRESULT end_hr = g_d2d_target->EndDraw();
    if (FAILED(end_hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: D2D EndDraw", end_hr); g_dx_resource_failure_logged = true; }
        if (end_hr == D2DERR_RECREATE_TARGET) ReleaseDxResources();
    }
}

HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* swap_chain, UINT sync_interval, UINT flags) {
    if (!g_dx_hook_installed || !g_dx_original_present) return E_FAIL;
    if (!g_inside_hook) {
        g_inside_hook = true;
        const auto frame = ++g_dx_present_count;
        if (frame == 1) Log(L"DX11 Present interceptado pela primeira vez.");
        if ((frame % 300) == 0) Log(L"DX11 Present continua ativo; frames=" + std::to_wstring(frame));
        if (!g_dx_notification_started) {
            g_dx_notification_started = true;
            g_dx_show_until = GetTickCount64() + 10000;
        }
        UpdateInputProbe(swap_chain);
        DrawDxNotification(swap_chain);
        g_inside_hook = false;
    }
    const HRESULT present_hr = g_dx_original_present(swap_chain, sync_interval, flags);
    // O SoH pode chamar ResizeBuffers entre dois Present. Não manter RTV,
    // superfície D2D ou referências ao backbuffer além deste frame; caso
    // contrário, o DXGI pode rejeitar a troca de tamanho ou o jogo pode usar
    // um recurso invalidado no frame seguinte.
    ReleaseDxResources();
    return present_hr;
}

void WriteAbsoluteJump(std::uint8_t* address, const void* destination) {
    address[0] = 0x48; address[1] = 0xB8;
    const auto target = reinterpret_cast<std::uint64_t>(destination);
    std::memcpy(address + 2, &target, sizeof(target));
    address[10] = 0xFF; address[11] = 0xE0;
}

bool InstallDxHook(IDXGISwapChain* dummy_swap_chain) {
    std::lock_guard lock(g_dx_hook_mutex);
    auto** vtable = *reinterpret_cast<void***>(dummy_swap_chain);
    g_dx_present_target = vtable[8];
    if (!g_dx_present_target) return false;
    constexpr SIZE_T patch_size = 12;
    std::memcpy(g_dx_saved_bytes.data(), g_dx_present_target, patch_size);
    g_dx_trampoline = VirtualAlloc(nullptr, patch_size + patch_size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_dx_trampoline) return false;
    std::memcpy(g_dx_trampoline, g_dx_saved_bytes.data(), patch_size);
    WriteAbsoluteJump(static_cast<std::uint8_t*>(g_dx_trampoline) + patch_size,
                      static_cast<std::uint8_t*>(g_dx_present_target) + patch_size);
    g_dx_original_present = reinterpret_cast<PresentFn>(g_dx_trampoline);
    DWORD old_protection = 0;
    if (!VirtualProtect(g_dx_present_target, patch_size, PAGE_EXECUTE_READWRITE, &old_protection)) {
        VirtualFree(g_dx_trampoline, 0, MEM_RELEASE); g_dx_trampoline = nullptr; g_dx_original_present = nullptr; return false;
    }
    WriteAbsoluteJump(static_cast<std::uint8_t*>(g_dx_present_target), &HookedPresent);
    FlushInstructionCache(GetCurrentProcess(), g_dx_present_target, patch_size);
    VirtualProtect(g_dx_present_target, patch_size, old_protection, &old_protection);
    g_dx_hook_installed = true;
    return true;
}

void UninstallDxHook() {
    std::lock_guard lock(g_dx_hook_mutex);
    g_dx_hook_installed = false;
    if (g_dx_present_target) {
        DWORD old_protection = 0;
        if (VirtualProtect(g_dx_present_target, g_dx_saved_bytes.size(), PAGE_EXECUTE_READWRITE, &old_protection)) {
            std::memcpy(g_dx_present_target, g_dx_saved_bytes.data(), g_dx_saved_bytes.size());
            FlushInstructionCache(GetCurrentProcess(), g_dx_present_target, g_dx_saved_bytes.size());
            VirtualProtect(g_dx_present_target, g_dx_saved_bytes.size(), old_protection, &old_protection);
        }
    }
    if (g_dx_trampoline) VirtualFree(g_dx_trampoline, 0, MEM_RELEASE);
    g_dx_trampoline = nullptr; g_dx_original_present = nullptr; g_dx_present_target = nullptr;
}

LRESULT CALLBACK DummyWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    return DefWindowProcW(window, message, wparam, lparam);
}

bool InitializeDxHook() {
    HMODULE d3d11 = LoadLibraryW(L"d3d11.dll");
    if (!d3d11) {
        Log(L"DX11: LoadLibrary(d3d11.dll) falhou; erro=" + std::to_wstring(GetLastError()));
        return false;
    }
    const wchar_t* class_name = L"SoHModLoaderDx11DummyWindow";
    WNDCLASSW wc{}; wc.lpfnWndProc = DummyWindowProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = class_name;
    RegisterClassW(&wc);
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, class_name, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    if (!window) {
        Log(L"DX11: CreateWindowEx da janela dummy falhou; erro=" + std::to_wstring(GetLastError()));
        return false;
    }
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 1; desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window; desc.SampleDesc.Count = 1; desc.Windowed = TRUE; desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ID3D11Device* device = nullptr; ID3D11DeviceContext* context = nullptr; IDXGISwapChain* swap_chain = nullptr;
    D3D_FEATURE_LEVEL feature_level{};
    const HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                                       D3D11_SDK_VERSION, &desc, &swap_chain, &device, &feature_level, &context);
    LogHRESULT(L"DX11: D3D11CreateDeviceAndSwapChain", hr);
    bool installed = SUCCEEDED(hr) && swap_chain && InstallDxHook(swap_chain);
    Log(installed ? L"DX11: Present encontrado na vtable dummy." : L"DX11: não foi possível instalar o trampoline de Present.");
    if (context) context->Release(); if (device) device->Release(); if (swap_chain) swap_chain->Release();
    DestroyWindow(window); UnregisterClassW(class_name, wc.hInstance);
    return installed;
}

BOOL WINAPI HookedWglSwapBuffers(HDC dc) {
    if (!g_inside_hook && g_enabled) {
        g_inside_hook = true;
        const auto frame = ++g_gl_present_count;
        if (frame == 1) Log(L"OpenGL wglSwapBuffers interceptado pela primeira vez.");
        if ((frame % 300) == 0) Log(L"OpenGL wglSwapBuffers continua ativo; frames=" + std::to_wstring(frame));
        if (!g_notification_started) { g_notification_started = true; g_show_until = GetTickCount64() + 10000; }
        DrawNotification(dc);
        g_inside_hook = false;
    }
    return g_original_swap_buffers ? g_original_swap_buffers(dc) : FALSE;
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) return false;
    ConfigureLogPath(context);
    Log(L"Inicializando plugin de diagnóstico OpenGL/DX11.");
    HMODULE opengl = GetModuleHandleW(L"opengl32.dll");
    if (!opengl) opengl = LoadLibraryW(L"opengl32.dll");
    g_original_swap_buffers = reinterpret_cast<WglSwapBuffersFn>(opengl ? GetProcAddress(opengl, "wglSwapBuffers") : nullptr);
    if (!g_original_swap_buffers) {
        Log(L"OpenGL: wglSwapBuffers não foi encontrado.");
        context->log(L"OpenGL overlay disabled: wglSwapBuffers was not found.");
    } else {
        Log(L"OpenGL: wglSwapBuffers encontrado.");
    }
    g_stop_watcher = false;
    if (g_original_swap_buffers) {
        g_enabled = PatchAllLoadedModules(true);
        Log(g_enabled ? L"OpenGL: hook instalado em pelo menos um módulo." : L"OpenGL: nenhuma IAT foi alterada ainda; watcher iniciado.");
        g_module_watcher = std::thread(WatchForLateLoadedModules);
    }
    const bool dx11_installed = InitializeDxHook();
    Log(dx11_installed ? L"DX11: hook Present instalado." : L"DX11: hook Present não foi instalado.");
    context->log(dx11_installed ? L"01_VisibleNotification.dll installed OpenGL and DirectX 11 overlay hooks."
                                : L"DirectX 11 overlay unavailable; continuing with OpenGL when available.");
    // The overlay is optional: failure to expose either graphics backend must
    // not make the external plugin loader reject the plugin.
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    Log(L"Encerrando plugin de diagnóstico.");
    g_enabled = false;
    g_stop_watcher = true;
    if (g_module_watcher.joinable()) g_module_watcher.join();
    PatchAllLoadedModules(false);
    UninstallInputProbe();
    UninstallDxHook();
    ReleaseDxResources();
    g_font_base = 0; g_notification_started = false; g_dx_notification_started = false;
    g_show_until = 0; g_dx_show_until = 0; g_original_swap_buffers = nullptr;
    Log(L"Plugin encerrado.");
    std::lock_guard lock(g_log_mutex);
    if (g_log_file.is_open()) g_log_file.close();
}
