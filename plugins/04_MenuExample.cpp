// Example mod for include/soh_menu_api.h: a new top tab with two side tabs, and a side tab inside Network.
// It only uses the two public headers: no addresses and nothing of the game.

#include <cstdio>

#include "soh_menu_api.h"
#include "soh_plugin_api.h"

namespace {

constexpr char kMod[] = "MenuExample"; // saved values: gMods.MenuExample.<key>

const SohMenuApi* g_menu = nullptr;
void (*g_log)(const wchar_t* message) = nullptr;
char g_last_change[96] = "Nada mudou desde que o jogo abriu.";

void Notify(const char* what, int value) {
    std::snprintf(g_last_change, sizeof(g_last_change), "Ultima mudanca: %s = %d", what, value);
}

void DrawOptions(void*) {
    int enabled = g_menu->get_int(kMod, "Enabled", 0);
    if (g_menu->checkbox("Ligado", &enabled)) {
        g_menu->set_int(kMod, "Enabled", enabled);
        Notify("Ligado", enabled);
    }

    int speed = g_menu->get_int(kMod, "Speed", 50);
    if (g_menu->slider_int("Velocidade", &speed, 0, 100)) {
        g_menu->set_int(kMod, "Speed", speed);
        Notify("Velocidade", speed);
    }

    int mode = g_menu->get_int(kMod, "Mode", 0);
    if (g_menu->combo("Modo", &mode, "Normal\0Dificil\0Heroico\0")) {
        g_menu->set_int(kMod, "Mode", mode);
        Notify("Modo", mode);
    }

    int clicks = g_menu->get_int(kMod, "Clicks", 0);
    if (g_menu->button("Somar um")) {
        g_menu->set_int(kMod, "Clicks", ++clicks);
        Notify("Cliques", clicks);
    }
    char line[48];
    std::snprintf(line, sizeof(line), "Cliques: %d", clicks);
    g_menu->text(line);

    char name[32];
    std::snprintf(name, sizeof(name), "%s", g_menu->get_string(kMod, "Name", ""));
    if (g_menu->input_text("Nome", name, sizeof(name))) {
        g_menu->set_string(kMod, "Name", name);
    }

    g_menu->text(g_last_change);

    if (SOH_MENU_HAS(g_menu, notify) && g_menu->button("Mostrar notificacao")) {
        SohNotification notification;
        SohNotificationInit(&notification);
        notification.prefix = "Exemplo:";
        notification.message = "notificacao do mod";
        char count[32];
        std::snprintf(count, sizeof(count), "(%d cliques)", clicks);
        notification.suffix = count;
        g_menu->notify(&notification);
    }
}

void DrawAbout(void*) {
    g_menu->text("Mod de exemplo do SoH Mod Loader.");
}

void DrawNetwork(void*) {
    g_menu->text("Uma aba lateral dentro de uma aba do jogo.");
    int enabled = g_menu->get_int(kMod, "Enabled", 0);
    if (g_menu->checkbox("Ligado", &enabled)) {
        g_menu->set_int(kMod, "Enabled", enabled);
    }
}

// The saved values can be read from here on: a real mod would apply them now.
void Ready(void*) {
    g_log(g_menu->get_int(kMod, "Enabled", 0) ? L"MenuExample: starts enabled." : L"MenuExample: starts disabled.");
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION) {
        return false;
    }
    g_log = context->log;
    g_menu = SohGetMenuApi();
    if (!g_menu) {
        g_log(L"MenuExample: no menu on this game; running without it.");
        return true;
    }
    g_menu->add_page("Exemplo", "Opcoes", &DrawOptions, nullptr);
    g_menu->add_page("Exemplo", "Sobre", &DrawAbout, nullptr);
    g_menu->add_page("Network", "Exemplo", &DrawNetwork, nullptr);
    g_menu->on_ready(&Ready, nullptr);
    return true;
}
