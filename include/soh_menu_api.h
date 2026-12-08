#pragma once

// Tabs and options in the Esc menu, for plugins of the SoH Mod Loader. This header is all a mod needs: the loader
// deals with the game's build, so the mod never sees an address.
//
//   1. In SohPluginInitialize, get the API with SohGetMenuApi() and register your pages with add_page().
//   2. Each time a page is on screen, the loader calls your draw function. Draw the controls there.
//   3. A control returns 1 on the frame its value changed; keep the value with set_int() or set_string().
//
// SohGetMenuApi() returns NULL when there is no menu to offer (older loader, or a soh.exe the loader does not
// know). The mod must keep working without it.

#include <windows.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOH_MENU_API_VERSION 1u

typedef void (*SohMenuFn)(void* user);

// A message in the corner of the screen, the same ones the game shows. Fill it with SohNotificationInit() first.
typedef struct SohNotification {
    uint32_t struct_size;

    // Up to three pieces of text side by side; each one may be NULL, but not all of them. UTF-8, cut at
    // SOH_NOTIFICATION_MAXIMUM_TEXT bytes. The texts are copied: they need not stay alive.
    const char* prefix;
    const char* message;
    const char* suffix;

    // 0xAABBGGRR; 0 keeps the game's color for that piece.
    uint32_t prefix_color;
    uint32_t message_color;
    uint32_t suffix_color;

    float seconds; // time on screen; 0 uses what the player chose in Settings > Notifications
    int mute;      // 1 shows it without the sound (the player can also silence them all in that menu)
} SohNotification;

#define SOH_NOTIFICATION_MAXIMUM_TEXT 255
#define SOH_NOTIFICATION_MAXIMUM_WAITING 32

typedef struct SohMenuApi {
    uint32_t struct_size;
    uint32_t version;

    // Registration: only during SohPluginInitialize.

    // Adds the side tab `page` inside the top tab `tab`. `tab` is one of the game's ("Settings", "Enhancements",
    // "Randomizer", "Network") or a new name, which creates a top tab. Pages of "Dev Tools" are not supported.
    // Returns 0 if refused (the name is taken or not valid); the reason goes to the loader's log.
    // Names have 1 to 32 characters. Use plain ASCII or UTF-8.
    int (*add_page)(const char* tab, const char* page, SohMenuFn draw, void* user);

    // Calls `ready` once, when the saved values can be read (the game is starting). Use it to apply them.
    int (*on_ready)(SohMenuFn ready, void* user);

    // Controls: only inside a draw function. Two controls of one page need different labels ("Name##2" shows "Name").
    void (*text)(const char* text);
    int (*checkbox)(const char* label, int* value);
    int (*slider_int)(const char* label, int* value, int minimum, int maximum);
    // `items` are separated by zeros and end with two: "First\0Second\0". `current` is the index.
    int (*combo)(const char* label, int* current, const char* items);
    int (*button)(const char* label); // 1 when clicked
    int (*input_text)(const char* label, char* buffer, size_t size);

    // Saved values: they live in shipofharkinian.json under gMods.<mod>.<key>, and the loader writes the file.
    // `mod` and `key` take letters, digits, '_' and '-'. Before on_ready, reading gives `fallback` and writing
    // does nothing. The string of get_string is only valid until the next call: copy it.
    int32_t (*get_int)(const char* mod, const char* key, int32_t fallback);
    void (*set_int)(const char* mod, const char* key, int32_t value);
    const char* (*get_string)(const char* mod, const char* key, const char* fallback);
    void (*set_string)(const char* mod, const char* key, const char* value);

    // Added after the first version of this struct: test SOH_MENU_HAS(api, canvas) before calling it.

    // A rectangle of `width` x `height` pixels filled with `background`, with `count` filled triangles on it, drawn in
    // the order given. `points` has x, y of the three corners (6 floats per triangle), counted from the top left
    // corner of the rectangle; what falls outside is cut. `colors` has one value per triangle. Colors are 0xAABBGGRR.
    // Only inside a draw function. At most SOH_MENU_MAXIMUM_TRIANGLES are drawn.
    void (*canvas)(float width, float height, uint32_t background, const float* points, const uint32_t* colors,
                   int count);

    // Added after canvas: test SOH_MENU_HAS(api, image) before calling it.

    // Shows a picture of `width` x `height` pixels (RGBA, one byte per channel, rows from the top) stretched to
    // `show_width` x `show_height`. `name` tells your pictures apart: start it with your mod's name. The pixels are only
    // sent to the game's renderer when `revision` or the size changes, so call it every frame and raise `revision` when
    // the picture changes. Returns 0 when nothing was shown (draw something else then, with canvas for example).
    // Only inside a draw function. Sizes up to 2048, and 16 different names for all mods together.
    int (*image)(const char* name, const uint8_t* rgba, int width, int height, uint32_t revision, float show_width,
                 float show_height);

    // Added after image: test SOH_MENU_HAS(api, notify) before calling it.

    // Shows a notification. Unlike the controls, it may be called at any time and from any thread, also inside
    // SohPluginInitialize: the loader shows it on the game's next frame. Returns 0 if it was refused (no text, too many
    // waiting, or this game cannot show notifications).
    int (*notify)(const SohNotification* notification);
} SohMenuApi;

#define SOH_MENU_HAS(api, field) ((api)->struct_size >= offsetof(SohMenuApi, field) + sizeof((api)->field))
#define SOH_MENU_MAXIMUM_TRIANGLES 40000

static inline void SohNotificationInit(SohNotification* notification) {
    ZeroMemory(notification, sizeof(*notification));
    notification->struct_size = sizeof(*notification);
}

typedef const SohMenuApi* (*SohModLoaderMenuApiFn)(uint32_t version);

// The loader is the version.dll next to soh.exe. Windows has a version.dll of its own, so the full path is used.
static inline const SohMenuApi* SohGetMenuApi(void) {
    wchar_t path[1024];
    const DWORD length = GetModuleFileNameW(NULL, path, 1024);
    DWORD end = length;
    HMODULE loader;
    SohModLoaderMenuApiFn get;
    if (length == 0 || length >= 1024) {
        return NULL;
    }
    while (end > 0 && path[end - 1] != L'\\') {
        --end;
    }
    if (end == 0 || end + 12 > 1024) {
        return NULL;
    }
    CopyMemory(path + end, L"version.dll", 12 * sizeof(wchar_t));
    loader = GetModuleHandleW(path);
    get = loader ? (SohModLoaderMenuApiFn)(void*)GetProcAddress(loader, "SohModLoaderMenuApi") : NULL;
    return get ? get(SOH_MENU_API_VERSION) : NULL;
}

#ifdef __cplusplus
}
#endif
