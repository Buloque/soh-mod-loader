#include <windows.h>
#include <gl/GL.h>
#include <psapi.h>

#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <thread>
#include <chrono>

#include "soh_plugin_api.h"

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "psapi.lib")

namespace {

using WglSwapBuffersFn = BOOL(WINAPI*)(HDC);

std::atomic_bool g_enabled{ false };
std::atomic_bool g_stop_watcher{ false };
WglSwapBuffersFn g_original_swap_buffers = nullptr;
GLuint g_font_base = 0;
ULONGLONG g_show_until = 0;
bool g_notification_started = false;
std::thread g_module_watcher;
thread_local bool g_inside_hook = false;

BOOL WINAPI HookedWglSwapBuffers(HDC dc);

bool PatchModuleImports(HMODULE module, bool install) {
    if (!module || !g_original_swap_buffers) {
        return false;
    }

    auto* base = reinterpret_cast<std::uint8_t*>(module);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }

    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }

    const auto& import_directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!import_directory.VirtualAddress) {
        return false;
    }

    auto* imports = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + import_directory.VirtualAddress);
    bool patched = false;
    for (; imports->Name != 0; ++imports) {
        const char* library = reinterpret_cast<const char*>(base + imports->Name);
        if (_stricmp(library, "opengl32.dll") != 0) {
            continue;
        }

        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imports->FirstThunk);
        for (; thunk->u1.Function != 0; ++thunk) {
            auto* slot = reinterpret_cast<std::uintptr_t*>(&thunk->u1.Function);
            const auto current = *slot;
            const auto original = reinterpret_cast<std::uintptr_t>(g_original_swap_buffers);
            const auto hook = reinterpret_cast<std::uintptr_t>(&HookedWglSwapBuffers);
            const auto replacement = install ? hook : original;
            if (install && current == original) {
                DWORD old_protection = 0;
                if (VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old_protection)) {
                    *slot = replacement;
                    VirtualProtect(slot, sizeof(*slot), old_protection, &old_protection);
                    patched = true;
                }
            } else if (!install && current == hook) {
                DWORD old_protection = 0;
                if (VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old_protection)) {
                    *slot = replacement;
                    VirtualProtect(slot, sizeof(*slot), old_protection, &old_protection);
                    patched = true;
                }
            }
        }
    }
    return patched;
}

bool PatchAllLoadedModules(bool install) {
    HMODULE modules[1024]{};
    DWORD bytes_needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes_needed)) {
        return false;
    }

    const DWORD module_count = static_cast<DWORD>(bytes_needed / sizeof(HMODULE));
    const DWORD module_capacity = static_cast<DWORD>(std::size(modules));
    const DWORD count = (std::min)(module_count, module_capacity);
    bool patched = false;
    for (DWORD index = 0; index < count; ++index) {
        patched = PatchModuleImports(modules[index], install) || patched;
    }
    return patched;
}

void WatchForLateLoadedModules() {
    for (int attempt = 0; attempt < 100 && !g_stop_watcher; ++attempt) {
        if (PatchAllLoadedModules(true)) {
            g_enabled = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void EnsureFont(HDC dc) {
    if (g_font_base != 0 || !dc || !wglGetCurrentContext()) {
        return;
    }

    g_font_base = glGenLists(96);
    if (!g_font_base) {
        return;
    }

    HFONT font = CreateFontW(
        24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (!font) {
        glDeleteLists(g_font_base, 96);
        g_font_base = 0;
        return;
    }

    HGDIOBJ previous = SelectObject(dc, font);
    if (!wglUseFontBitmapsW(dc, 32, 96, g_font_base)) {
        glDeleteLists(g_font_base, 96);
        g_font_base = 0;
    }
    SelectObject(dc, previous);
    DeleteObject(font);
}

void DrawNotification(HDC dc) {
    if (GetTickCount64() >= g_show_until || !wglGetCurrentContext()) {
        return;
    }

    GLint viewport[4]{};
    glGetIntegerv(GL_VIEWPORT, viewport);
    const float width = static_cast<float>(viewport[2]);
    const float height = static_cast<float>(viewport[3]);
    if (width <= 0.0f || height <= 0.0f) {
        return;
    }

    EnsureFont(dc);

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const float left = width - 590.0f;
    const float top = 28.0f;
    const float right = width - 28.0f;
    const float bottom = top + 82.0f;

    glColor4f(0.08f, 0.11f, 0.17f, 0.92f);
    glBegin(GL_QUADS);
    glVertex2f(left, top);
    glVertex2f(right, top);
    glVertex2f(right, bottom);
    glVertex2f(left, bottom);
    glEnd();

    glColor4f(0.35f, 0.67f, 1.0f, 1.0f);
    glLineWidth(2.0f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(left, top);
    glVertex2f(right, top);
    glVertex2f(right, bottom);
    glVertex2f(left, bottom);
    glEnd();

    if (g_font_base != 0) {
        constexpr char text[] = "Mod externo carregado com sucesso";
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        glRasterPos2f(left + 30.0f, top + 50.0f);
        glListBase(g_font_base - 32);
        glCallLists(static_cast<GLsizei>(std::strlen(text)), GL_UNSIGNED_BYTE, text);
    }

    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glPopAttrib();
}

BOOL WINAPI HookedWglSwapBuffers(HDC dc) {
    if (!g_inside_hook && g_enabled) {
        g_inside_hook = true;
        if (!g_notification_started) {
            g_notification_started = true;
            g_show_until = GetTickCount64() + 10000;
        }
        DrawNotification(dc);
        g_inside_hook = false;
    }
    return g_original_swap_buffers ? g_original_swap_buffers(dc) : FALSE;
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) {
        return false;
    }

    HMODULE opengl = GetModuleHandleW(L"opengl32.dll");
    if (!opengl) {
        opengl = LoadLibraryW(L"opengl32.dll");
    }
    g_original_swap_buffers = reinterpret_cast<WglSwapBuffersFn>(
        opengl ? GetProcAddress(opengl, "wglSwapBuffers") : nullptr);
    if (!g_original_swap_buffers) {
        context->log(L"OpenGL overlay disabled: wglSwapBuffers was not found.");
        return false;
    }

    g_stop_watcher = false;
    g_enabled = PatchAllLoadedModules(true);
    g_module_watcher = std::thread(WatchForLateLoadedModules);
    context->log(L"01_VisibleNotification.dll installed the OpenGL overlay hook watcher.");
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    g_enabled = false;
    g_stop_watcher = true;
    if (g_module_watcher.joinable()) {
        g_module_watcher.join();
    }
    PatchAllLoadedModules(false);
    g_font_base = 0;
    g_notification_started = false;
    g_original_swap_buffers = nullptr;
}
