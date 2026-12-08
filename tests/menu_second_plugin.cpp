// A second well behaved mod, to check in the game that two of them live together: same page name in another tab,
// same control labels, a page in the first mod's tab and its name in the "MOD LOADED:" list.

#include <string>

#include "soh_menu_api.h"
#include "soh_plugin_api.h"

namespace {

constexpr char kMod[] = "MenuSecond";
const SohMenuApi* g_menu = nullptr;

void Draw(void*) {
    int enabled = g_menu->get_int(kMod, "Enabled", 0);
    if (g_menu->checkbox("Ligado", &enabled)) {
        g_menu->set_int(kMod, "Enabled", enabled);
    }
    int clicks = g_menu->get_int(kMod, "Clicks", 0);
    if (g_menu->button("Somar um")) {
        g_menu->set_int(kMod, "Clicks", ++clicks);
    }
    g_menu->text(("Cliques do segundo mod: " + std::to_string(clicks)).c_str());
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context) {
        return false;
    }
    wchar_t current[1024] = {};
    GetEnvironmentVariableW(L"SOH_MODLOADER_MODS", current, 1024);
    std::wstring names = current;
    names += names.empty() ? L"" : L";";
    names += L"Segundo Mod de Exemplo";
    SetEnvironmentVariableW(L"SOH_MODLOADER_MODS", names.c_str());

    g_menu = SohGetMenuApi();
    if (g_menu) {
        g_menu->add_page("Exemplo 2", "Opcoes", &Draw, nullptr);
        g_menu->add_page("Exemplo", "Segundo", &Draw, nullptr);
        g_menu->add_page("Network", "Exemplo 2", &Draw, nullptr);
    }
    return true;
}
