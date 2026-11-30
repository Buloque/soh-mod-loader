#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOH_PLUGIN_API_VERSION 1u

struct SohPluginContext {
    unsigned int api_version;
    const wchar_t* game_directory;
    const wchar_t* plugin_directory;
    void (*log)(const wchar_t* message);
};

typedef bool (*SohPluginInitializeFn)(const SohPluginContext* context);
typedef void (*SohPluginShutdownFn)();

#ifdef __cplusplus
}
#endif
