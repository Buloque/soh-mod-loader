#include <windows.h>

#include "soh_plugin_api.h"
#include "soh_external_mod_api.h"

namespace {
const SohPluginContext* g_context = nullptr;
}

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) {
        return false;
    }

    g_context = context;
    g_context->log(L"01_VisibleNotification.dll initialized successfully.");

    const HMODULE gameModule = GetModuleHandleW(nullptr);
    const auto getApi = reinterpret_cast<SohExternalModApiGetFn>(
        gameModule ? GetProcAddress(gameModule, "SohExternalModApi_Get") : nullptr);
    SohExternalModApi api{};
    if (!getApi || !getApi(SOH_EXTERNAL_MOD_API_VERSION, sizeof(api), &api) ||
        !api.is_ready || !api.emit_notification || !api.is_ready()) {
        g_context->log(L"SoH external UI API is unavailable; notification mod is inactive.");
        return false;
    }

    constexpr char message[] = "Mod externo carregado com sucesso na interface do SoH";
    const SohExternalNotificationRequest request{
        message,
        8.0f,
        1,
    };
    if (!api.emit_notification(&request)) {
        g_context->log(L"SoH external UI API rejected the notification.");
        return false;
    }

    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    if (g_context && g_context->log) {
        g_context->log(L"01_VisibleNotification.dll shutting down.");
    }
    g_context = nullptr;
}
