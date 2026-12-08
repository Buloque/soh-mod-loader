// The rules of include/soh_menu_api.h that do not need the game.

#include <cstdio>

#include "menu_tabs.h"

extern "C" const SohMenuApi* SohModLoaderMenuApi(uint32_t version);

namespace {

int g_failures = 0;

void Check(const char* name, bool passed) {
    std::printf("%s  %s\n", passed ? "PASS" : "FAIL", name);
    g_failures += passed ? 0 : 1;
}

void Draw(void*) {
}

bool Add(const char* tab, const char* page) {
    return soh_loader::RegisterPage(tab, page, &Draw, nullptr);
}

} // namespace

int main() {
    using soh_loader::IsValidKey;

    Check("before the start: refused", !Add("Mod", "Page"));
    soh_loader::OpenMenuRegistration(nullptr);
    Check("unknown executable: no API", SohModLoaderMenuApi(SOH_MENU_API_VERSION) == nullptr);
    Check("new tab", Add("Mod", "Page"));
    Check("second page of the same tab", Add("Mod", "Other"));
    Check("page inside a game tab", Add("Network", "Mod"));
    Check("repeated page", !Add("Mod", "Page"));
    Check("game page", !Add("Network", "Sail"));
    Check("page only Co-op has", !Add("Network", "Zelda Online"));
    Check("part of a game page name is free", Add("Network", "Crowd"));
    Check("Dev Tools", !Add("Dev Tools", "Mod"));
    Check("empty names", !Add("", "Page") && !Add("Mod", ""));
    Check("32 characters", Add("12345678901234567890123456789012", "Page"));
    Check("33 characters", !Add("123456789012345678901234567890123", "Page"));
    Check("null arguments", !Add(nullptr, "Page") && !soh_loader::RegisterPage("Mod", "New", nullptr, nullptr));
    soh_loader::InstallMenuTabs();
    Check("after the start: refused", !Add("Mod", "Late"));
    Check("good keys", IsValidKey("MenuExample") && IsValidKey("max_speed-2"));
    Check("bad keys", !IsValidKey("") && !IsValidKey("a.b") && !IsValidKey("a b") && !IsValidKey(nullptr));

    using soh_loader::QueueNotification;
    SohNotification note;
    SohNotificationInit(&note);
    Check("notification without text: refused", !QueueNotification(&note) && !QueueNotification(nullptr));
    note.message = "";
    Check("notification with empty text: refused", !QueueNotification(&note));
    note.message = "Hello";
    note.struct_size = 4;
    Check("notification of a wrong size: refused", !QueueNotification(&note));
    note.struct_size = sizeof(note);
    int accepted = 0;
    for (int i = 0; i < SOH_NOTIFICATION_MAXIMUM_WAITING + 5; ++i) {
        accepted += QueueNotification(&note) ? 1 : 0;
    }
    Check("only so many notifications wait", accepted == SOH_NOTIFICATION_MAXIMUM_WAITING);

    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
