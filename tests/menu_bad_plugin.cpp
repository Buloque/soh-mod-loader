// A badly behaved mod, to check in the game that the loader refuses or contains what it does.
// Load it together with 04_MenuExample (its file name must sort after it).

#include "soh_menu_api.h"
#include "soh_plugin_api.h"

namespace {

const SohMenuApi* g_menu = nullptr;

void Crash(void*) {
    g_menu->text("Antes do erro.");
    volatile int* nowhere = nullptr;
    *nowhere = 1;
}

void CrashOnReady(void*) {
    volatile int* nowhere = nullptr;
    *nowhere = 1;
}

void Draw(void*) {
    g_menu->text("Pagina de um segundo mod na aba Exemplo.");
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    g_menu = context ? SohGetMenuApi() : nullptr;
    if (!g_menu) {
        return true;
    }
    // Each line logs what the loader answered; the first three must be refused.
    const bool refused = !g_menu->add_page("Exemplo", "Opcoes", &Draw, nullptr) &&
                         !g_menu->add_page("Network", "Sail", &Draw, nullptr) &&
                         !g_menu->add_page("Dev Tools", "Meu", &Draw, nullptr);
    context->log(refused ? L"BadMod: repeated names refused." : L"BadMod: FAIL, a repeated name was accepted.");
    g_menu->add_page("Exemplo", "Outro mod", &Draw, nullptr);
    g_menu->add_page("Settings", "Quebrado", &Crash, nullptr);
    g_menu->on_ready(&CrashOnReady, nullptr);
    return true;
}
