// Tests of the mod list: which widget ends the About section, and hooking next to another mod.
//     cmake --build build --config Release --target mod_list_test && build\Release\mod_list_test.exe
#include <cstdio>
#include <cstring>
#include <string>

#include "mod_list.h"

namespace {

int g_failures = 0;
std::wstring g_log;

void Check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    g_failures += ok ? 0 : 1;
}

struct Widget {
    const char* name;
    int type;
};

// Returns the index of the widget after which the list is drawn, -1 for never, -2 for more than once.
template <std::size_t N>
int DrawnAfter(soh_loader::AboutTracker& tracker, const Widget (&widgets)[N], std::uint32_t versions) {
    int drawn = -1;
    for (std::size_t i = 0; i < N; ++i) {
        if (tracker.OnWidget(widgets[i].name, widgets[i].type, versions)) {
            drawn = drawn == -1 ? static_cast<int>(i) : -2;
        }
    }
    return drawn;
}

constexpr int kSeparator = soh_loader::kWidgetSeparatorText;
constexpr int kText = soh_loader::kWidgetText;
constexpr int kSlider = 7;

void TrackerTests() {
    const Widget official[] = { { "About", kSeparator }, { "Ship Of Harkinian", kText }, { "9.3.2", kText },
                                { "PAL GC", kText }, { "NTSC 1.2", kText }, { "Master Volume", kSlider } };
    const Widget coop[] = { { "About", kSeparator },  { "Ship Of Harkinian", kText }, { "Branch: main", kText },
                            { "Commit: 7b91", kText }, { "NTSC 1.2", kText } };
    const Widget old_vmk[] = { { "About", kSeparator }, { "Ship Of Harkinian", kText }, { "9.3.2", kText },
                               { "NTSC 1.2", kText },   { "MOD LOADED:", kText },       { "LinkSprint", kText } };
    const Widget other[] = { { "About", kSeparator }, { "Something else", kText }, { "9.3.2", kText } };

    soh_loader::AboutTracker tracker;
    Check(DrawnAfter(tracker, official, 2) == 4, "release build: after the last game version");
    Check(DrawnAfter(tracker, official, 2) == 4, "release build: again on the next frame");
    Check(DrawnAfter(tracker, coop, 1) == 4, "build without tag: after the last game version");
    const Widget no_versions[] = { { "About", kSeparator }, { "Ship Of Harkinian", kText }, { "9.3.2", kText } };
    Check(DrawnAfter(tracker, no_versions, 0) == 2, "no game version found: after the build version");
    Check(DrawnAfter(tracker, other, 0) == -1, "another section called About: nothing");

    soh_loader::AboutTracker legacy;
    DrawnAfter(legacy, old_vmk, 1);
    Check(DrawnAfter(legacy, old_vmk, 1) == -1, "a mod already draws the list: no duplicate");
}

using Function = int (*)(int);
Function g_other_next = nullptr;
Function g_loader_next = nullptr;
std::string g_calls;

int OtherDetour(int value) {
    g_calls += "other;";
    return g_other_next(value) + 100;
}

int LoaderDetour(int value) {
    g_calls += "loader;";
    return g_loader_next(value) + 10;
}

// 14 one-byte instructions, then: mov eax, ecx; inc eax; ret
unsigned char* MakeFunction() {
    auto* code = static_cast<unsigned char*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::memset(code, 0x90, 14);
    const unsigned char body[] = { 0x89, 0xC8, 0xFF, 0xC0, 0xC3 };
    std::memcpy(code + 14, body, sizeof(body));
    return code;
}

void HookTests() {
    unsigned char prologue[14];
    std::memset(prologue, 0x90, sizeof(prologue));

    unsigned char* alone = MakeFunction();
    Check(soh_loader::HookFunction(alone, prologue, sizeof(prologue), reinterpret_cast<void*>(&LoaderDetour),
                                   reinterpret_cast<void**>(&g_loader_next)),
          "hook an untouched function");
    g_calls.clear();
    Check(reinterpret_cast<Function>(alone)(1) == 12 && g_calls == "loader;", "detour and original both run");

    unsigned char* shared = MakeFunction();
    // The other mod hooks first, the way LinkSprint does.
    Check(soh_loader::HookFunction(shared, prologue, sizeof(prologue), reinterpret_cast<void*>(&OtherDetour),
                                   reinterpret_cast<void**>(&g_other_next)),
          "other mod hooks first");
    Check(soh_loader::HookFunction(shared, prologue, sizeof(prologue), reinterpret_cast<void*>(&LoaderDetour),
                                   reinterpret_cast<void**>(&g_loader_next)),
          "loader hooks on top of it");
    g_calls.clear();
    Check(reinterpret_cast<Function>(shared)(1) == 112 && g_calls == "loader;other;", "both detours and the original run");

    unsigned char* foreign = MakeFunction();
    foreign[0] = 0xE9; // a jump of another kind
    void* next = nullptr;
    Check(!soh_loader::HookFunction(foreign, prologue, sizeof(prologue), reinterpret_cast<void*>(&LoaderDetour), &next)
              && foreign[0] == 0xE9 && foreign[1] == 0x90,
          "unknown bytes are left alone");

    // 13 bytes of prologue (Co-op's menu function): the 12-byte jump.
    unsigned char* tight = MakeFunction();
    std::memmove(tight + 13, tight + 14, 5);
    Check(soh_loader::HookFunction(tight, prologue, 13, reinterpret_cast<void*>(&OtherDetour),
                                   reinterpret_cast<void**>(&g_other_next)),
          "hook a short prologue");
    Check(soh_loader::HookFunction(tight, prologue, 13, reinterpret_cast<void*>(&LoaderDetour),
                                   reinterpret_cast<void**>(&g_loader_next)),
          "hook on top of a short jump");
    g_calls.clear();
    Check(reinterpret_cast<Function>(tight)(1) == 112 && g_calls == "loader;other;", "short prologue: all three run");
    Check(!soh_loader::HookFunction(MakeFunction(), prologue, 11, reinterpret_cast<void*>(&LoaderDetour), &next),
          "a prologue too short is refused");
}

void Log(const wchar_t* message) {
    g_log = message;
}

} // namespace

int main() {
    TrackerTests();
    HookTests();
    soh_loader::InstallModList(&Log);
    Check(g_log.find(L"unknown soh.exe") != std::wstring::npos, "unknown executable: nothing is hooked");
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
