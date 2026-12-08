#include "menu_tabs.h"
#include "mod_list.h"

#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

namespace soh_loader {
namespace {

// Addresses taken from the soh.pdb of each release.
struct Build {
    std::uint32_t time_date_stamp;
    std::uint32_t size_of_image;
    std::uint32_t add_menu_network;     // called once, while the menu is being built
    unsigned char network_prologue[21]; // whole instructions, none of them position dependent
    std::size_t network_prologue_length;
    std::uint32_t save_config;          // ConsoleVariable::Save, what writes shipofharkinian.json
    unsigned char save_prologue[16];
    std::size_t save_prologue_length;
    std::uint32_t add_menu_entry;
    std::uint32_t add_sidebar_entry;
    std::uint32_t add_widget;
    std::uint32_t text_wrapped;
    std::uint32_t checkbox;
    std::uint32_t slider_int;
    std::uint32_t combo;
    std::uint32_t button;
    std::uint32_t input_text;
    std::uint32_t is_any_item_active;
    std::uint32_t push_id;
    std::uint32_t pop_id;
    std::uint32_t cvar_get_integer;
    std::uint32_t cvar_set_integer;
    std::uint32_t cvar_get_string;
    std::uint32_t cvar_set_string;
    std::uint32_t cvar_save;
    std::uint32_t get_window_draw_list;
    std::uint32_t get_cursor_screen_pos;
    std::uint32_t dummy;
    std::uint32_t add_rect_filled; // methods of ImDrawList
    std::uint32_t add_triangle_filled;
    std::uint32_t push_clip_rect;
    std::uint32_t pop_clip_rect;
    std::uint32_t image;
    // The renderer is only known while the game runs: its table of virtual functions is where the loader learns it.
    std::uint32_t d3d11_functions;
    std::uint32_t d3d11_start_frame;
    std::uint32_t opengl_functions;
    std::uint32_t opengl_start_frame;
    std::uint32_t notification_emit; // Notification::Emit
};

constexpr Build kBuilds[] = {
    // Ship of Harkinian 9.3.2 (SoH-Dewey-Charlie-Win64)
    { 0x6B160C01u, 0x07E7D000u,
      0x008805B0u,
      { 0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
        0x48, 0x8D, 0xAC, 0x24, 0x88, 0xFE, 0xFF, 0xFF }, 21,
      0x00D779A0u,
      { 0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xD1 }, 14,
      0x00851E10u, 0x00865F90u, 0x00866290u,
      0x010117F0u, 0x00FFE540u, 0x0100D750u, 0x01002C40u, 0x00FFDAF0u, 0x01005D30u,
      0x0102FCA0u, 0x010383E0u, 0x01037D80u,
      0x00D48B70u, 0x00D490C0u, 0x00D48BE0u, 0x00D49130u, 0x00D48F00u,
      0x0102DCF0u, 0x0102C990u, 0x01004090u, 0x010528B0u, 0x01052DB0u, 0x010569E0u, 0x01056730u,
      0x01004E90u, 0x012EEAD0u, 0x00DE7A70u, 0x012EAC00u, 0x00DE1AF0u,
      0x00801720u },
    // Ocarina Story Co-op v1.0.5
    { 0x6AE85AC8u, 0x02CC5000u,
      0x00F40430u,
      { 0x48, 0x89, 0x4C, 0x24, 0x08, 0x57, 0x48, 0x81, 0xEC, 0x30, 0x0D, 0x00, 0x00 }, 13,
      0x01635560u,
      { 0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xD9 }, 16,
      0x00EE9CD0u, 0x00F0BE00u, 0x00F0BF00u,
      0x017E8610u, 0x017D5260u, 0x017E44B0u, 0x017D99D0u, 0x017D4810u, 0x017DC980u,
      0x018064E0u, 0x0180EC50u, 0x0180E5F0u,
      0x01606490u, 0x01606A70u, 0x01606510u, 0x01606AE0u, 0x01606880u,
      0x018044B0u, 0x018032D0u, 0x017DAE90u, 0x01828790u, 0x01828CE0u, 0x0182C840u, 0x0182C590u,
      0x017DBAA0u, 0x01B3D7B8u, 0x016A4F90u, 0x01B391D8u, 0x0169F090u,
      0x00E7C3A0u },
};

// The game's top tabs and side tabs (SohMenu*.cpp). A mod page cannot take one of these names.
// One list for every build (9.3.2 and Co-op together), so a mod is answered the same way on all of them.
struct GameTab {
    const char* name;
    const char* pages; // separated and surrounded by '|'
};
constexpr GameTab kGameTabs[] = {
    { "Settings", "|General|Audio|Graphics|Controls|Input Viewer|Notifications|Mod Menu|Presets|Language|Search|" },
    { "Enhancements", "|Quality of Life|Skips & Speed-ups|Graphics|Items|Fixes|Difficulty|Minigames|Extra Modes|"
                      "Cheats|Cosmetics Editor|Audio Editor|Gameplay Stats|Time Splits|Timers|" },
    { "Randomizer", "|General|Starting Items|Check Locations|Locations|Tricks/Glitches|Plandomizer|Item Tracker|"
                    "Entrance Tracker|Check Tracker|Hint Tracker|" },
    { "Network", "|Sail|Crowd Control|Anchor|Zelda Online|" },
    { "Dev Tools", nullptr }, // built after our hook point: no mod pages there
};
constexpr std::size_t kMaximumName = 32;

struct Page {
    std::string tab;
    std::string page;
    SohMenuFn draw;
    void* user;
    bool broken;
};
struct Ready {
    SohMenuFn function;
    void* user;
};
struct NewTab {
    std::string name;
    std::string sidebar_cvar; // the game keeps the pointer
};

// std::deque: elements stay where they are, and the menu keeps pointers to them.
std::deque<Page> g_pages;
std::deque<Ready> g_ready_functions;
std::deque<NewTab> g_new_tabs;

const Build* g_build = nullptr;
bool g_open = false;    // plugins may register
bool g_ready = false;   // the game's CVars exist
bool g_drawing = false; // inside a page's draw function
bool g_dirty = false;   // a value changed and the file was not written yet
void (*g_log)(const wchar_t* message) = nullptr;

void Log(const std::string& message) {
    const int size = g_log ? MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, nullptr, 0) : 0;
    if (size > 0) {
        std::wstring wide(static_cast<std::size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, wide.data(), size);
        g_log(wide.c_str());
    }
}

// The game's types (MenuTypes.h).
struct WidgetInfo;
struct WidgetPath {
    std::string section;
    std::string sidebar;
    int column;
};
constexpr int kWidgetCustom = 21;
constexpr std::size_t kTypeOffset = 0x28;
constexpr std::size_t kCustomFunctionOffset = 0x110; // after name, cVar, type, options, valuePointer and 3 functions
struct ImVec2 {
    float x, y;
};
struct ImVec4 {
    float x, y, z, w;
};
// Notification::Options (Notification.h), the same in 9.3.2 and Co-op. Passed by value: the game destroys it.
struct NotificationOptions {
    std::uint32_t id = 0;
    const char* item_icon = nullptr;
    std::string prefix;
    ImVec4 prefix_color{ 0.5f, 0.5f, 1.0f, 1.0f };
    std::string message;
    ImVec4 message_color{ 0.7f, 0.7f, 0.7f, 1.0f };
    std::string suffix;
    ImVec4 suffix_color{ 1.0f, 0.5f, 0.5f, 1.0f };
    float remaining_time = 0.0f; // seconds
    bool mute = false;
};

// The game's own functions.
struct Game {
    void (*add_menu_entry)(void* menu, std::string name, const char* sidebar_cvar);
    void (*add_sidebar_entry)(void* menu, std::string tab, std::string page, std::uint32_t columns);
    unsigned char* (*add_widget)(void* menu, WidgetPath& path, std::string name, int type);
    void (*text_wrapped)(const char* format, ...);
    bool (*checkbox)(const char* label, bool* value);
    bool (*slider_int)(const char* label, int* value, int minimum, int maximum, const char* format, int flags);
    bool (*combo)(const char* label, int* current, const char* items, int height);
    bool (*button)(const char* label, const ImVec2& size);
    bool (*input_text)(const char* label, char* buffer, std::size_t size, int flags, void* callback, void* user);
    bool (*is_any_item_active)();
    void (*push_id)(const char* id);
    void (*pop_id)();
    std::int32_t (*get_integer)(const char* name, std::int32_t fallback);
    void (*set_integer)(const char* name, std::int32_t value);
    const char* (*get_string)(const char* name, const char* fallback);
    void (*set_string)(const char* name, const char* value);
    void (*save)();
    void* (*get_window_draw_list)();
    // ImVec2 has constructors, so the game returns it through a pointer given by the caller.
    ImVec2* (*get_cursor_screen_pos)(ImVec2* result);
    void (*dummy)(const ImVec2& size);
    void (*add_rect_filled)(void* list, const ImVec2& low, const ImVec2& high, std::uint32_t color, float rounding,
                            int flags);
    void (*add_triangle_filled)(void* list, const ImVec2& a, const ImVec2& b, const ImVec2& c, std::uint32_t color);
    void (*push_clip_rect)(void* list, const ImVec2& low, const ImVec2& high, bool intersect);
    void (*pop_clip_rect)(void* list);
    void (*image)(void* texture, const ImVec2& size, const ImVec2& uv0, const ImVec2& uv1);
    void (*notification_emit)(NotificationOptions notification);
} g_game{};

using AddMenuNetworkFn = void (*)(void* menu);
using SaveConfigFn = void (*)(void* variables);
AddMenuNetworkFn g_next_network = nullptr;
SaveConfigFn g_next_save = nullptr; // set only when the save hook is in place

// ---- The API the plugins see ----

int ApiAddPage(const char* tab, const char* page, SohMenuFn draw, void* user) {
    return RegisterPage(tab, page, draw, user) ? 1 : 0;
}

int ApiOnReady(SohMenuFn ready, void* user) {
    if (!g_open || !ready) {
        return 0;
    }
    g_ready_functions.push_back({ ready, user });
    return 1;
}

void ApiText(const char* text) {
    if (g_drawing && text) {
        g_game.text_wrapped("%s", text);
    }
}

int ApiCheckbox(const char* label, int* value) {
    if (!g_drawing || !label || !value) {
        return 0;
    }
    bool checked = *value != 0;
    const bool changed = g_game.checkbox(label, &checked);
    *value = checked ? 1 : 0;
    return changed ? 1 : 0;
}

int ApiSliderInt(const char* label, int* value, int minimum, int maximum) {
    return g_drawing && label && value && g_game.slider_int(label, value, minimum, maximum, "%d", 0) ? 1 : 0;
}

int ApiCombo(const char* label, int* current, const char* items) {
    return g_drawing && label && current && items && g_game.combo(label, current, items, -1) ? 1 : 0;
}

int ApiButton(const char* label) {
    return g_drawing && label && g_game.button(label, ImVec2{ 0.0f, 0.0f }) ? 1 : 0;
}

int ApiInputText(const char* label, char* buffer, std::size_t size) {
    return g_drawing && label && buffer && size && g_game.input_text(label, buffer, size, 0, nullptr, nullptr) ? 1 : 0;
}

void ApiCanvas(float width, float height, std::uint32_t background, const float* points, const std::uint32_t* colors,
               int count) {
    if (!g_drawing || !(width >= 1.0f && width <= 4096.0f) || !(height >= 1.0f && height <= 4096.0f)) {
        return;
    }
    void* list = g_game.get_window_draw_list();
    ImVec2 origin{};
    g_game.get_cursor_screen_pos(&origin);
    const ImVec2 end{ origin.x + width, origin.y + height };
    g_game.add_rect_filled(list, origin, end, background, 0.0f, 0);
    if (points && colors && count > 0) {
        const int total = count < SOH_MENU_MAXIMUM_TRIANGLES ? count : SOH_MENU_MAXIMUM_TRIANGLES;
        g_game.push_clip_rect(list, origin, end, true);
        for (int i = 0; i < total; ++i) {
            const float* p = points + 6 * static_cast<std::size_t>(i);
            g_game.add_triangle_filled(list, ImVec2{ origin.x + p[0], origin.y + p[1] },
                                       ImVec2{ origin.x + p[2], origin.y + p[3] },
                                       ImVec2{ origin.x + p[4], origin.y + p[5] }, colors[i]);
        }
        g_game.pop_clip_rect(list);
    }
    g_game.dummy(ImVec2{ width, height }); // takes the room, so the next control goes below
}

// ---- Pictures ----

// Places of the functions of Fast::GfxRenderingAPI in its table, the same for Direct3D 11 and OpenGL.
constexpr int kNewTexture = 10;
constexpr int kSelectTexture = 11;
constexpr int kUploadTexture = 12;
constexpr int kSetSamplerParameters = 13;
constexpr int kStartFrame = 22;
constexpr int kGetTextureById = 40;
constexpr std::size_t kMaximumPictures = 16;

struct Picture {
    std::string name;
    void* renderer;
    std::uint32_t texture;
    std::uint32_t revision;
    int width, height;
};
std::vector<Picture> g_pictures;
void* g_renderer = nullptr; // the game's renderer, seen when it starts a frame

// ---- Notifications ----

// The game keeps them in a list without a lock, that its interface reads. So any thread only adds here, and the start of
// a frame, on the thread that draws the interface, hands them to the game.
std::mutex g_notification_lock;
std::vector<NotificationOptions> g_notifications;
bool g_notifications_unavailable = false; // the frames could not be watched

std::string Cut(const char* text) {
    if (!text) {
        return {};
    }
    std::size_t length = strnlen(text, SOH_NOTIFICATION_MAXIMUM_TEXT + 1);
    if (length > SOH_NOTIFICATION_MAXIMUM_TEXT) {
        length = SOH_NOTIFICATION_MAXIMUM_TEXT;
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
            --length; // not in the middle of a UTF-8 character
        }
    }
    return std::string(text, length);
}

void SetColor(ImVec4& color, std::uint32_t value) {
    if (value != 0) {
        color = { (value & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, ((value >> 16) & 255) / 255.0f,
                  (value >> 24) / 255.0f };
    }
}

void DeliverNotifications() {
    if (!g_ready) {
        return;
    }
    std::vector<NotificationOptions> waiting;
    {
        const std::lock_guard<std::mutex> lock(g_notification_lock);
        waiting.swap(g_notifications);
    }
    for (NotificationOptions& notification : waiting) {
        g_game.notification_emit(std::move(notification));
    }
}

using StartFrameFn = void (*)(void* renderer);
StartFrameFn g_next_d3d11_frame = nullptr;
StartFrameFn g_next_opengl_frame = nullptr;

void D3d11Frame(void* renderer) {
    g_renderer = renderer;
    DeliverNotifications();
    g_next_d3d11_frame(renderer);
}

void OpenGlFrame(void* renderer) {
    g_renderer = renderer;
    DeliverNotifications();
    g_next_opengl_frame(renderer);
}

// Replaces one entry of a table of virtual functions, if it holds what is expected.
void WatchFrames(unsigned char* base, std::uint32_t table, std::uint32_t expected, StartFrameFn detour,
                 StartFrameFn& next) {
    void** slot = reinterpret_cast<void**>(base + table) + kStartFrame;
    DWORD before = 0;
    if (*slot != base + expected || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &before)) {
        return; // pictures stay unavailable; the rest of the menu works
    }
    next = reinterpret_cast<StartFrameFn>(*slot);
    *slot = reinterpret_cast<void*>(detour);
    VirtualProtect(slot, sizeof(void*), before, &before);
}

template <class Function> Function Virtual(void* object, int index) {
    return reinterpret_cast<Function>((*static_cast<void***>(object))[index]);
}

int ApiImage(const char* name, const std::uint8_t* rgba, int width, int height, std::uint32_t revision,
             float show_width, float show_height) {
    if (!g_drawing || !g_renderer || !name || !rgba || width < 1 || width > 2048 || height < 1 || height > 2048 ||
        !(show_width >= 1.0f && show_width <= 4096.0f) || !(show_height >= 1.0f && show_height <= 4096.0f)) {
        return 0;
    }
    Picture* picture = nullptr;
    for (Picture& other : g_pictures) {
        if (other.name == name) {
            picture = &other;
        }
    }
    if (!picture) {
        if (g_pictures.size() >= kMaximumPictures) {
            return 0;
        }
        g_pictures.push_back({ name, nullptr, 0, 0, 0, 0 });
        picture = &g_pictures.back();
    }
    bool send = picture->revision != revision || picture->width != width || picture->height != height;
    if (picture->renderer != g_renderer) {
        picture->renderer = g_renderer;
        picture->texture = Virtual<std::uint32_t (*)(void*)>(g_renderer, kNewTexture)(g_renderer);
        send = true;
    }
    if (send) {
        // The same steps the game takes for the pictures of its own menus.
        Virtual<void (*)(void*, int, std::uint32_t)>(g_renderer, kSelectTexture)(g_renderer, 0, picture->texture);
        Virtual<void (*)(void*, const std::uint8_t*, std::uint32_t, std::uint32_t)>(g_renderer, kUploadTexture)(
            g_renderer, rgba, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
        // Smooth, without repetition (2 is G_TX_CLAMP).
        Virtual<void (*)(void*, int, bool, std::uint32_t, std::uint32_t)>(g_renderer, kSetSamplerParameters)(
            g_renderer, 0, true, 2u, 2u);
        picture->revision = revision;
        picture->width = width;
        picture->height = height;
    }
    void* texture = Virtual<void* (*)(void*, int)>(g_renderer, kGetTextureById)(g_renderer,
                                                                              static_cast<int>(picture->texture));
    g_game.image(texture, ImVec2{ show_width, show_height }, ImVec2{ 0.0f, 0.0f }, ImVec2{ 1.0f, 1.0f });
    return 1;
}

std::string CvarName(const char* mod, const char* key) {
    return std::string("gMods.") + mod + "." + key;
}

std::int32_t ApiGetInt(const char* mod, const char* key, std::int32_t fallback) {
    if (!g_ready || !IsValidKey(mod) || !IsValidKey(key)) {
        return fallback;
    }
    return g_game.get_integer(CvarName(mod, key).c_str(), fallback);
}

const char* ApiGetString(const char* mod, const char* key, const char* fallback) {
    if (!g_ready || !IsValidKey(mod) || !IsValidKey(key)) {
        return fallback;
    }
    return g_game.get_string(CvarName(mod, key).c_str(), fallback);
}

// Inside a page the file is written when the player lets go of the control, not on every frame of a drag.
void Changed() {
    if (g_drawing) {
        g_dirty = true;
    } else {
        g_game.save();
    }
}

void ApiSetInt(const char* mod, const char* key, std::int32_t value) {
    if (g_ready && IsValidKey(mod) && IsValidKey(key)) {
        g_game.set_integer(CvarName(mod, key).c_str(), value);
        Changed();
    }
}

void ApiSetString(const char* mod, const char* key, const char* value) {
    if (g_ready && value && IsValidKey(mod) && IsValidKey(key)) {
        g_game.set_string(CvarName(mod, key).c_str(), value);
        Changed();
    }
}

int ApiNotify(const SohNotification* notification) {
    return QueueNotification(notification) ? 1 : 0;
}

constexpr SohMenuApi kApi = {
    sizeof(SohMenuApi), SOH_MENU_API_VERSION,
    &ApiAddPage,        &ApiOnReady,
    &ApiText,           &ApiCheckbox,
    &ApiSliderInt,      &ApiCombo,
    &ApiButton,         &ApiInputText,
    &ApiGetInt,         &ApiSetInt,
    &ApiGetString,      &ApiSetString,
    &ApiCanvas,         &ApiImage,
    &ApiNotify,
};

// ---- Building the menu ----

// A mod that crashes here loses its page (or its start-up call), not the game.
bool CallSafely(SohMenuFn function, void* user) {
    __try {
        function(user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DrawPage(Page& page) {
    if (page.broken) {
        g_game.text_wrapped("%s", "Esta pagina parou por causa de um erro no mod.");
        return;
    }
    // Search shows pages of several mods together, so each one gets its own ImGui ID.
    g_game.push_id(page.tab.c_str());
    g_game.push_id(page.page.c_str());
    g_drawing = true;
    if (!CallSafely(page.draw, page.user)) {
        page.broken = true;
        Log("Menu: the draw function of " + page.tab + " > " + page.page + " crashed; the page was turned off.");
    }
    g_drawing = false;
    g_game.pop_id();
    g_game.pop_id();
    if (g_dirty && !g_game.is_any_item_active()) {
        g_dirty = false;
        g_game.save();
    }
}

bool IsGameTab(const std::string& name) {
    for (const GameTab& tab : kGameTabs) {
        if (name == tab.name) {
            return true;
        }
    }
    return false;
}

constexpr char kActiveTabCvar[] = "gSettings.Menu.ActiveHeader";

// The game closes with an error when the saved top tab does not exist (the mod was removed, or the game was
// updated), so a mod's tab is never written as the last one: the file gets "Settings" instead.
void SaveDetour(void* variables) {
    const std::string active = g_game.get_string(kActiveTabCvar, "Settings");
    const bool ours = !IsGameTab(active);
    if (ours) {
        g_game.set_string(kActiveTabCvar, "Settings");
    }
    g_next_save(variables);
    if (ours) {
        g_game.set_string(kActiveTabCvar, active.c_str());
    }
}

bool CreateTopTab(void* menu, const std::string& name) {
    for (const NewTab& tab : g_new_tabs) {
        if (tab.name == name) {
            return true;
        }
    }
    if (!g_next_save) {
        Log("Menu: the config could not be protected; the top tab " + name + " was not created.");
        return false;
    }
    std::string cvar = "gMods.Loader.Tab_";
    for (const char c : name) {
        const char one[2] = { c, '\0' };
        cvar += IsValidKey(one) ? c : '_';
    }
    g_new_tabs.push_back({ name, cvar });
    g_game.add_menu_entry(menu, name, g_new_tabs.back().sidebar_cvar.c_str());
    return true;
}

void BuildPage(void* menu, Page& page) {
    if (!IsGameTab(page.tab) && !CreateTopTab(menu, page.tab)) {
        return;
    }
    g_game.add_sidebar_entry(menu, page.tab, page.page, 1);
    WidgetPath path{ page.tab, page.page, 0 };
    // The widget's name is what the menu's search matches.
    unsigned char* widget = g_game.add_widget(menu, path, page.tab + " " + page.page, kWidgetCustom);
    auto* function = reinterpret_cast<std::function<void(WidgetInfo&)>*>(widget + kCustomFunctionOffset);
    if (*reinterpret_cast<const int*>(widget + kTypeOffset) != kWidgetCustom || *function) {
        Log("Menu: unexpected widget layout; " + page.tab + " > " + page.page + " was left empty.");
        return;
    }
    Page* kept = &page;
    *function = [kept](WidgetInfo&) { DrawPage(*kept); };
    Log("Menu: created " + page.tab + " > " + page.page + ".");
}

void BuildMenu(void* menu) {
    g_ready = true;
    for (const Ready& ready : g_ready_functions) {
        if (!CallSafely(ready.function, ready.user)) {
            Log("Menu: an on_ready function crashed.");
        }
    }
    for (Page& page : g_pages) {
        BuildPage(menu, page);
    }
}

// Apart from the __try below, which cannot live next to a std::string.
void LogBuildFailure() {
    Log("Menu: the tabs could not be created.");
}

void BuildMenuSafely(void* menu) {
    __try {
        BuildMenu(menu);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LogBuildFailure();
    }
}

void NetworkDetour(void* menu) {
    g_next_network(menu);
    BuildMenuSafely(menu);
}

template <class Function> void Bind(Function& function, unsigned char* base, std::uint32_t address) {
    function = reinterpret_cast<Function>(base + address);
}

const Build* FindBuild() {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    for (const Build& build : kBuilds) {
        if (nt->FileHeader.TimeDateStamp == build.time_date_stamp &&
            nt->OptionalHeader.SizeOfImage == build.size_of_image) {
            return &build;
        }
    }
    return nullptr;
}

} // namespace

bool IsValidKey(const char* name) {
    if (!name || !*name) {
        return false;
    }
    for (const char* c = name; *c; ++c) {
        const bool plain = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9');
        if (!plain && *c != '_' && *c != '-') {
            return false;
        }
    }
    return true;
}

bool QueueNotification(const SohNotification* source) {
    if (!source || source->struct_size < sizeof(SohNotification) || g_notifications_unavailable) {
        return false;
    }
    NotificationOptions notification;
    notification.prefix = Cut(source->prefix);
    notification.message = Cut(source->message);
    notification.suffix = Cut(source->suffix);
    if (notification.prefix.empty() && notification.message.empty() && notification.suffix.empty()) {
        return false;
    }
    SetColor(notification.prefix_color, source->prefix_color);
    SetColor(notification.message_color, source->message_color);
    SetColor(notification.suffix_color, source->suffix_color);
    // Anything that is not a positive number (also NaN) keeps 0: the player's duration.
    if (source->seconds > 0.0f) {
        notification.remaining_time = source->seconds < 600.0f ? source->seconds : 600.0f;
    }
    notification.mute = source->mute != 0;

    const std::lock_guard<std::mutex> lock(g_notification_lock);
    if (g_notifications.size() >= SOH_NOTIFICATION_MAXIMUM_WAITING) {
        return false;
    }
    g_notifications.push_back(std::move(notification));
    return true;
}

bool RegisterPage(const char* tab, const char* page, SohMenuFn draw, void* user) {
    if (!g_open) {
        Log("Menu: add_page is only accepted during SohPluginInitialize.");
        return false;
    }
    if (!tab || !page || !draw || !*tab || !*page || strnlen(tab, kMaximumName + 1) > kMaximumName ||
        strnlen(page, kMaximumName + 1) > kMaximumName) {
        Log("Menu: add_page refused: tab and page need 1 to 32 characters, and a draw function.");
        return false;
    }
    const std::string full = std::string(tab) + " > " + page;
    for (const GameTab& game : kGameTabs) {
        if (std::strcmp(tab, game.name) != 0) {
            continue;
        }
        if (!game.pages) {
            Log("Menu: " + full + " refused: this tab of the game does not take mod pages.");
            return false;
        }
        if (std::strstr(game.pages, (std::string("|") + page + "|").c_str())) {
            Log("Menu: " + full + " refused: the game already has this page.");
            return false;
        }
    }
    for (const Page& other : g_pages) {
        if (other.tab == tab && other.page == page) {
            Log("Menu: " + full + " refused: another mod already uses this name.");
            return false;
        }
    }
    g_pages.push_back({ tab, page, draw, user, false });
    return true;
}

void OpenMenuRegistration(void (*log)(const wchar_t* message)) {
    g_log = log;
    g_build = FindBuild();
    g_open = true;
}

void InstallMenuTabs() {
    g_open = false;
    if (!g_build || (g_pages.empty() && g_ready_functions.empty())) {
        return; // nothing was asked for: the game is left alone
    }
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    const Build& build = *g_build;
    Bind(g_game.add_menu_entry, base, build.add_menu_entry);
    Bind(g_game.add_sidebar_entry, base, build.add_sidebar_entry);
    Bind(g_game.add_widget, base, build.add_widget);
    Bind(g_game.text_wrapped, base, build.text_wrapped);
    Bind(g_game.checkbox, base, build.checkbox);
    Bind(g_game.slider_int, base, build.slider_int);
    Bind(g_game.combo, base, build.combo);
    Bind(g_game.button, base, build.button);
    Bind(g_game.input_text, base, build.input_text);
    Bind(g_game.is_any_item_active, base, build.is_any_item_active);
    Bind(g_game.push_id, base, build.push_id);
    Bind(g_game.pop_id, base, build.pop_id);
    Bind(g_game.get_integer, base, build.cvar_get_integer);
    Bind(g_game.set_integer, base, build.cvar_set_integer);
    Bind(g_game.get_string, base, build.cvar_get_string);
    Bind(g_game.set_string, base, build.cvar_set_string);
    Bind(g_game.save, base, build.cvar_save);
    Bind(g_game.get_window_draw_list, base, build.get_window_draw_list);
    Bind(g_game.get_cursor_screen_pos, base, build.get_cursor_screen_pos);
    Bind(g_game.dummy, base, build.dummy);
    Bind(g_game.add_rect_filled, base, build.add_rect_filled);
    Bind(g_game.add_triangle_filled, base, build.add_triangle_filled);
    Bind(g_game.push_clip_rect, base, build.push_clip_rect);
    Bind(g_game.pop_clip_rect, base, build.pop_clip_rect);
    Bind(g_game.image, base, build.image);
    Bind(g_game.notification_emit, base, build.notification_emit);
    WatchFrames(base, build.d3d11_functions, build.d3d11_start_frame, &D3d11Frame, g_next_d3d11_frame);
    WatchFrames(base, build.opengl_functions, build.opengl_start_frame, &OpenGlFrame, g_next_opengl_frame);
    g_notifications_unavailable = !g_next_d3d11_frame && !g_next_opengl_frame;

    HookFunction(base + build.save_config, build.save_prologue, build.save_prologue_length,
                 reinterpret_cast<void*>(&SaveDetour), reinterpret_cast<void**>(&g_next_save));
    if (!HookFunction(base + build.add_menu_network, build.network_prologue, build.network_prologue_length,
                      reinterpret_cast<void*>(&NetworkDetour), reinterpret_cast<void**>(&g_next_network))) {
        Log("Menu: the menu was changed by something else; no tab will be added.");
    }
}

} // namespace soh_loader

// Exported by version.dll. NULL means unavailable: unknown soh.exe, or the loader started too late to add tabs.
extern "C" const SohMenuApi* SohModLoaderMenuApi(std::uint32_t version) {
    if (!soh_loader::g_build || version == 0 || version > SOH_MENU_API_VERSION) {
        return nullptr;
    }
    return &soh_loader::kApi;
}
