#include <windows.h>

#include "soh_plugin_api.h"

namespace {
const SohPluginContext* g_context = nullptr;
}

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) {
        return false;
    }

    g_context = context;
    g_context->log(L"01_VisibleNotification.dll initialized successfully.");

    MessageBoxW(
        nullptr,
        L"O mod Lua ZIP Test foi carregado com sucesso pelo SoH Mod Loader.",
        L"SoH Mod Loader — mod carregado",
        MB_OK | MB_ICONINFORMATION | MB_TOPMOST
    );

    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    if (g_context && g_context->log) {
        g_context->log(L"01_VisibleNotification.dll shutting down.");
    }
    g_context = nullptr;
}
