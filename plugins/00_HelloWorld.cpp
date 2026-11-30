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
    g_context->log(L"00_HelloWorld.dll initialized successfully.");
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    if (g_context && g_context->log) {
        g_context->log(L"00_HelloWorld.dll shutting down.");
    }
    g_context = nullptr;
}
