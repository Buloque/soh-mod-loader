#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <gl/GL.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>

#include "soh_plugin_api.h"

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "d3d11.lib")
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
bool g_dx_resource_failure_logged = false;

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
    if (g_dx_real_swap_chain) { g_dx_real_swap_chain->Release(); g_dx_real_swap_chain = nullptr; }
    g_dx_resource_failure_logged = false;
}

bool EnsureDxResources(IDXGISwapChain* swap_chain) {
    if (g_dx_real_swap_chain != swap_chain) {
        ReleaseDxResources();
        g_dx_real_swap_chain = swap_chain;
        g_dx_real_swap_chain->AddRef();
    }
    if (g_d2d_target) return true;
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2d_factory);
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: D2D1CreateFactory", hr); g_dx_resource_failure_logged = true; }
        ReleaseDxResources();
        return false;
    }
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&g_dwrite_factory));
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: DWriteCreateFactory", hr); g_dx_resource_failure_logged = true; }
        ReleaseDxResources();
        return false;
    }
    hr = g_dwrite_factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 24.0f,
                                             L"pt-BR", &g_dwrite_format);
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: CreateTextFormat", hr); g_dx_resource_failure_logged = true; }
        ReleaseDxResources();
        return false;
    }
    IDXGISurface* surface = nullptr;
    DXGI_SWAP_CHAIN_DESC desc{};
    hr = swap_chain->GetDesc(&desc);
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) { LogHRESULT(L"DX11: IDXGISwapChain::GetDesc", hr); g_dx_resource_failure_logged = true; }
        ReleaseDxResources();
        return false;
    }
    Log(L"DX11: swap chain format=" + std::to_wstring(static_cast<unsigned long>(desc.BufferDesc.Format)));
    hr = swap_chain->GetBuffer(0, __uuidof(IDXGISurface), reinterpret_cast<void**>(&surface));
    if (FAILED(hr) && !g_dx_resource_failure_logged) LogHRESULT(L"DX11: IDXGISwapChain::GetBuffer IDXGISurface", hr);
    if (SUCCEEDED(hr)) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(desc.BufferDesc.Format, D2D1_ALPHA_MODE_IGNORE));
        hr = g_d2d_factory->CreateDxgiSurfaceRenderTarget(surface, &props, &g_d2d_target);
        if (FAILED(hr) && !g_dx_resource_failure_logged) LogHRESULT(L"DX11: CreateDxgiSurfaceRenderTarget", hr);
        surface->Release();
    }
    if (FAILED(hr) || !g_d2d_target) {
        g_dx_resource_failure_logged = true;
        ReleaseDxResources();
        return false;
    }
    hr = g_d2d_target->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.11f, 0.17f, 0.92f), &g_d2d_brush);
    if (FAILED(hr)) {
        if (!g_dx_resource_failure_logged) LogHRESULT(L"DX11: CreateSolidColorBrush", hr);
        ReleaseDxResources();
        return false;
    }
    return true;
}

void DrawDxNotification(IDXGISwapChain* swap_chain) {
    if (!EnsureDxResources(swap_chain)) return;
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swap_chain->GetDesc(&desc)) || desc.BufferDesc.Width == 0 || desc.BufferDesc.Height == 0) return;
    const float width = static_cast<float>(desc.BufferDesc.Width), height = static_cast<float>(desc.BufferDesc.Height);
    const D2D1_RECT_F panel{(std::max)(0.0f, width - 590.0f), 28.0f, width - 28.0f, 110.0f};
    g_d2d_target->BeginDraw();
    g_d2d_target->FillRectangle(panel, g_d2d_brush);
    g_d2d_brush->SetColor(D2D1::ColorF(0.35f, 0.67f, 1.0f, 1.0f));
    g_d2d_target->DrawRectangle(panel, g_d2d_brush, 2.0f);
    g_d2d_brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    g_d2d_target->DrawText(L"Mod externo carregado com sucesso", 32, g_dwrite_format,
                           D2D1::RectF(panel.left + 30.0f, panel.top + 22.0f, panel.right - 20.0f, panel.bottom), g_d2d_brush);
    const HRESULT hr = g_d2d_target->EndDraw();
    if (FAILED(hr)) {
        LogHRESULT(L"DX11: D2D EndDraw", hr);
        if (hr == D2DERR_RECREATE_TARGET) ReleaseDxResources();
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
        DrawDxNotification(swap_chain);
        g_inside_hook = false;
    }
    return g_dx_original_present(swap_chain, sync_interval, flags);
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
    UninstallDxHook();
    ReleaseDxResources();
    g_font_base = 0; g_notification_started = false; g_dx_notification_started = false;
    g_show_until = 0; g_dx_show_until = 0; g_original_swap_buffers = nullptr;
    Log(L"Plugin encerrado.");
    std::lock_guard lock(g_log_mutex);
    if (g_log_file.is_open()) g_log_file.close();
}
