#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "menu_tabs.h"
#include "mod_list.h"
#include "package_loader.h"
#include "soh_plugin_api.h"

namespace {

HMODULE g_real_version = nullptr;
std::vector<HMODULE> g_plugins;
std::mutex g_log_mutex;

void Log(const std::wstring& message) {
    std::lock_guard lock(g_log_mutex);
    OutputDebugStringW((L"[SoHModLoader] " + message + L"\n").c_str());
}

void PluginLog(const wchar_t* message) {
    Log(message ? message : L"<plugin emitted a null log message>");
}

bool InitializePluginSafely(SohPluginInitializeFn initialize, const SohPluginContext* context) {
    __try {
        return initialize(context);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool LoadRealVersionDll() {
    wchar_t system_directory[MAX_PATH]{};
    const UINT length = GetSystemDirectoryW(system_directory, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        Log(L"GetSystemDirectoryW failed.");
        return false;
    }

    std::filesystem::path path(system_directory);
    path /= L"version.dll";
    g_real_version = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!g_real_version) {
        Log(L"Could not load the real System32\\version.dll.");
        return false;
    }

    Log(L"Loaded the real System32\\version.dll.");
    return true;
}

std::filesystem::path GetGameDirectory() {
    wchar_t module_path[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, module_path, static_cast<DWORD>(std::size(module_path)));
    if (length == 0 || length >= std::size(module_path)) {
        return std::filesystem::current_path();
    }
    return std::filesystem::path(module_path).parent_path();
}

void LoadPlugins() {
    const std::filesystem::path game_directory = GetGameDirectory();
    const std::filesystem::path plugin_directory = game_directory / L"plugins";

    std::error_code error;
    std::filesystem::create_directories(plugin_directory, error);
    if (error) {
        Log(L"Could not create the plugins directory.");
        return;
    }

    std::vector<std::filesystem::path> candidates;
    for (const auto& entry : std::filesystem::directory_iterator(plugin_directory, error)) {
        if (error) {
            Log(L"Could not enumerate the plugins directory.");
            return;
        }
        if (entry.is_regular_file(error) && entry.path().extension() == L".dll") {
            candidates.push_back(entry.path());
        }
    }
    std::sort(candidates.begin(), candidates.end());

    const auto packaged_plugins = soh_loader::DiscoverPackagedPlugins(
        game_directory,
        soh_loader::PackageLog{&Log}
    );
    candidates.insert(candidates.end(), packaged_plugins.begin(), packaged_plugins.end());

    const std::wstring game_directory_string = game_directory.wstring();

    for (const auto& path : candidates) {
        HMODULE module = LoadLibraryW(path.c_str());
        if (!module) {
            Log(L"Failed to load plugin: " + path.filename().wstring());
            continue;
        }

        const auto initialize = reinterpret_cast<SohPluginInitializeFn>(
            GetProcAddress(module, "SohPluginInitialize"));
        if (!initialize) {
            Log(L"Ignoring plugin without SohPluginInitialize: " + path.filename().wstring());
            FreeLibrary(module);
            continue;
        }

        const std::wstring plugin_directory_string = path.parent_path().wstring();
        const SohPluginContext context{
            SOH_PLUGIN_API_VERSION,
            game_directory_string.c_str(),
            plugin_directory_string.c_str(),
            &PluginLog,
        };

        const bool initialized = InitializePluginSafely(initialize, &context);

        if (!initialized) {
            Log(L"Plugin initialization failed: " + path.filename().wstring());
            FreeLibrary(module);
            continue;
        }

        g_plugins.push_back(module);
        Log(L"Loaded plugin: " + path.filename().wstring());
    }
}

DWORD WINAPI LoaderThread(void*) {
    LoadRealVersionDll();
    LoadPlugins();
    return 0;
}

// Plugins that change game code must be in place before the game runs. When this DLL is loaded together with the
// executable, the loader borrows the entry point: plugins load first, on the main thread, and then the game starts.
using EntryPoint = DWORD(WINAPI*)(void*);
constexpr size_t kPatchSize = 12; // mov rax, address; jmp rax
unsigned char* g_entry = nullptr;
unsigned char g_entry_bytes[kPatchSize]{};

bool WriteEntry(const unsigned char* bytes) {
    DWORD protection = 0;
    if (!VirtualProtect(g_entry, kPatchSize, PAGE_EXECUTE_READWRITE, &protection)) {
        return false;
    }
    CopyMemory(g_entry, bytes, kPatchSize);
    VirtualProtect(g_entry, kPatchSize, protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), g_entry, kPatchSize);
    return true;
}

DWORD WINAPI StartPluginsThenGame(void* parameter) {
    WriteEntry(g_entry_bytes);
    soh_loader::OpenMenuRegistration(&PluginLog);
    LoaderThread(nullptr);
    // After the plugins, so a mod that hooks the same menu function finds its original bytes.
    soh_loader::InstallModList(&PluginLog);
    soh_loader::InstallMenuTabs();
    return reinterpret_cast<EntryPoint>(g_entry)(parameter);
}

bool HookEntryPoint() {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->OptionalHeader.AddressOfEntryPoint == 0) {
        return false;
    }
    g_entry = base + nt->OptionalHeader.AddressOfEntryPoint;
    CopyMemory(g_entry_bytes, g_entry, kPatchSize);

    unsigned char jump[kPatchSize] = { 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0 };
    const auto destination = reinterpret_cast<ULONG_PTR>(&StartPluginsThenGame);
    CopyMemory(jump + 2, &destination, sizeof(destination));
    return WriteEntry(jump);
}

FARPROC RealExport(const char* name) {
    if (!g_real_version) {
        LoadRealVersionDll();
    }
    return g_real_version ? GetProcAddress(g_real_version, name) : nullptr;
}

} // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        // reserved is set when the DLL is loaded with the process, before the game's entry point has run.
        if (reserved != nullptr && HookEntryPoint()) {
            return TRUE;
        }
        HANDLE thread = CreateThread(nullptr, 0, &LoaderThread, nullptr, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
        }
    }
    return TRUE;
}

#define FORWARD_VERSION_EXPORT(return_type, name, args, call_args) \
    extern "C" return_type WINAPI Proxy_##name args { \
        using Function = return_type (WINAPI*) args; \
        static Function function = nullptr; \
        if (!function) function = reinterpret_cast<Function>(RealExport(#name)); \
        return function ? function call_args : static_cast<return_type>(0); \
    }

FORWARD_VERSION_EXPORT(BOOL, GetFileVersionInfoA, (LPCSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FORWARD_VERSION_EXPORT(BOOL, GetFileVersionInfoW, (LPCWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FORWARD_VERSION_EXPORT(BOOL, GetFileVersionInfoByHandle, (DWORD a, HANDLE b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FORWARD_VERSION_EXPORT(BOOL, GetFileVersionInfoExA, (DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FORWARD_VERSION_EXPORT(BOOL, GetFileVersionInfoExW, (DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FORWARD_VERSION_EXPORT(DWORD, GetFileVersionInfoSizeA, (LPCSTR a, LPDWORD b), (a, b))
FORWARD_VERSION_EXPORT(DWORD, GetFileVersionInfoSizeW, (LPCWSTR a, LPDWORD b), (a, b))
FORWARD_VERSION_EXPORT(DWORD, GetFileVersionInfoSizeExA, (DWORD a, LPCSTR b, LPDWORD c), (a, b, c))
FORWARD_VERSION_EXPORT(DWORD, GetFileVersionInfoSizeExW, (DWORD a, LPCWSTR b, LPDWORD c), (a, b, c))
FORWARD_VERSION_EXPORT(BOOL, VerFindFileA, (DWORD a, LPSTR b, LPSTR c, LPSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FORWARD_VERSION_EXPORT(BOOL, VerFindFileW, (DWORD a, LPWSTR b, LPWSTR c, LPWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FORWARD_VERSION_EXPORT(DWORD, VerInstallFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FORWARD_VERSION_EXPORT(DWORD, VerInstallFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FORWARD_VERSION_EXPORT(DWORD, VerLanguageNameA, (DWORD a, LPSTR b, DWORD c), (a, b, c))
FORWARD_VERSION_EXPORT(DWORD, VerLanguageNameW, (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FORWARD_VERSION_EXPORT(BOOL, VerQueryValueA, (LPCVOID a, LPCSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FORWARD_VERSION_EXPORT(BOOL, VerQueryValueW, (LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d), (a, b, c, d))
