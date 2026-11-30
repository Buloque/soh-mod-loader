#include <windows.h>

#include <string>

#include "soh_plugin_api.h"
#include "vanilla_runtime_bridge.h"

namespace {
const SohPluginContext* g_context = nullptr;
vanilla_mkb::RuntimeBridge g_bridge;

void Log(const std::wstring& message) {
    if (g_context && g_context->log) {
        g_context->log(message.c_str());
    }
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) {
        return false;
    }

    g_context = context;
    Log(L"03_VanillaMouseKeyboard.dll initialized in stage 2 read-only mode.");
    Log(L"scope=build_fingerprint_and_signature_discovery; behavior=no_game_input_mutation; hooks=none");

    const HMODULE main_module = GetModuleHandleW(nullptr);
    const auto report = g_bridge.Discover(main_module);
    if (report.module.path.empty()) {
        Log(L"runtime_bridge_discovery_failed=module_headers_or_path");
        return true;
    }

    Log(L"runtime_bridge_fingerprint=" + vanilla_mkb::FormatFingerprint(report.module));
    for (const auto& signature : report.signatures) {
        Log(L"runtime_bridge_signature=" + vanilla_mkb::FormatSignatureMatch(signature));
    }

    if (report.ready) {
        Log(L"runtime_bridge_ready=true");
    } else {
        Log(L"runtime_bridge_ready=false; reason=no_reviewed_build_signature");
    }
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    Log(L"03_VanillaMouseKeyboard.dll shutting down; no hooks were installed.");
    g_context = nullptr;
}
