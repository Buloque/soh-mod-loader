#include "mod_list.h"

#include <cstring>
#include <string>

namespace soh_loader {
namespace {

// Addresses taken from the soh.pdb of each release.
struct Build {
    std::uint32_t time_date_stamp;
    std::uint32_t size_of_image;
    std::uint32_t menu_draw_item;
    unsigned char prologue[16]; // whole instructions, none of them position dependent
    std::size_t prologue_length;
    std::uint32_t text_wrapped;
    std::uint32_t align_text_to_frame_padding;
    std::uint32_t get_num_game_versions;
};

constexpr Build kBuilds[] = {
    // Ship of Harkinian 9.3.2 (SoH-Dewey-Charlie-Win64)
    { 0x6B160C01u, 0x07E7D000u, 0x00852600u,
      { 0x48, 0x8B, 0xC4, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 }, 14,
      0x010117F0u, 0x00FFC6C0u, 0x0081C8D0u },
    // Ocarina Story Co-op v1.0.5
    { 0x6AE85AC8u, 0x02CC5000u, 0x00EE9EB0u,
      { 0x44, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10 }, 15,
      0x017E8610u, 0x017D3070u, 0x00EA6870u },
};

constexpr std::size_t kJumpSize = 14; // jmp qword ptr [rip+0]; <address>
constexpr unsigned char kJump[6] = { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
constexpr std::size_t kShortJumpSize = 12; // mov rax, <address>; jmp rax (rax carries no argument)
constexpr std::size_t kTypeOffset = 0x28; // WidgetInfo: std::string name; const char* cVar; WidgetType type;

// Menu::MenuDrawItem takes (this, widget, color) in 9.3.2 and (this, widget, width, color) in Co-op.
// All of them travel in registers, so one four-argument detour serves both.
using MenuDrawItemFn = void (*)(void* menu, void* widget, std::uintptr_t third, std::uintptr_t fourth);

MenuDrawItemFn g_next = nullptr;
void (*g_text_wrapped)(const char* format, ...) = nullptr;
void (*g_align_text)() = nullptr;
std::uint32_t (*g_get_num_game_versions)() = nullptr;
AboutTracker g_tracker;
bool g_disabled = false;

void DrawLine(const char* text) {
    g_align_text();
    g_text_wrapped("%s", text);
}

void DrawList() {
    const DWORD size = GetEnvironmentVariableW(L"SOH_MODLOADER_MODS", nullptr, 0);
    if (size < 2) {
        return;
    }
    std::wstring names(size, L'\0');
    const DWORD length = GetEnvironmentVariableW(L"SOH_MODLOADER_MODS", names.data(), size);
    if (length == 0 || length >= size) {
        return;
    }
    names.resize(length);

    bool header_drawn = false;
    for (std::size_t start = 0; start < names.size();) {
        std::size_t end = names.find(L';', start);
        if (end == std::wstring::npos) {
            end = names.size();
        }
        if (end > start) {
            char utf8[512]{};
            if (WideCharToMultiByte(CP_UTF8, 0, names.data() + start, static_cast<int>(end - start), utf8,
                                    static_cast<int>(sizeof(utf8) - 1), nullptr, nullptr) > 0) {
                if (!header_drawn) {
                    DrawLine("MOD LOADED:");
                    header_drawn = true;
                }
                DrawLine(utf8);
            }
        }
        start = end + 1;
    }
}

void AfterWidget(const unsigned char* widget) {
    // The name is the game's std::string: 16 bytes of buffer or pointer, then size and capacity.
    const auto capacity = *reinterpret_cast<const std::size_t*>(widget + 24);
    const char* name = capacity > 15 ? *reinterpret_cast<const char* const*>(widget)
                                     : reinterpret_cast<const char*>(widget);
    const int type = *reinterpret_cast<const int*>(widget + kTypeOffset);

    static std::uint32_t game_versions = 0;
    if (type == kWidgetSeparatorText && std::strcmp(name, "About") == 0) {
        game_versions = g_get_num_game_versions();
    }
    if (g_tracker.OnWidget(name, type, game_versions)) {
        DrawList();
    }
}

void AfterWidgetSafely(const unsigned char* widget) {
    __try {
        AfterWidget(widget);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_disabled = true;
    }
}

void Detour(void* menu, void* widget, std::uintptr_t third, std::uintptr_t fourth) {
    g_next(menu, widget, third, fourth);
    if (widget && !g_disabled) {
        AfterWidgetSafely(static_cast<const unsigned char*>(widget));
    }
}

bool WriteCode(unsigned char* target, const unsigned char* bytes, std::size_t length) {
    DWORD protection = 0;
    if (!VirtualProtect(target, length, PAGE_EXECUTE_READWRITE, &protection)) {
        return false;
    }
    std::memcpy(target, bytes, length);
    VirtualProtect(target, length, protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), target, length);
    return true;
}

void WriteJump(unsigned char* destination, const void* address) {
    std::memcpy(destination, kJump, sizeof(kJump));
    std::memcpy(destination + sizeof(kJump), &address, sizeof(address));
}

bool IsShortJump(const unsigned char* code) {
    return code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xE0;
}

} // namespace

bool AboutTracker::OnWidget(const char* name, int type, std::uint32_t game_versions) {
    if (type == kWidgetText && std::strcmp(name, "MOD LOADED:") == 0) {
        drawn_by_a_mod_ = true;
    }
    // About is: separator "About", "Ship Of Harkinian", the version (or "Branch: " and "Commit: "), and one text
    // per game version found.
    if (type == kWidgetSeparatorText) {
        state_ = std::strcmp(name, "About") == 0 ? 1 : 0;
        return false;
    }
    if (type != kWidgetText) {
        state_ = 0;
        return false;
    }
    switch (state_) {
        case 1:
            state_ = std::strcmp(name, "Ship Of Harkinian") == 0 ? 2 : 0;
            return false;
        case 2:
            remaining_ = game_versions + (std::strncmp(name, "Branch: ", 8) == 0 ? 1u : 0u);
            state_ = 3;
            break;
        case 3:
            --remaining_;
            break;
        default:
            return false;
    }
    if (remaining_ != 0) {
        return false;
    }
    state_ = 0;
    return !drawn_by_a_mod_;
}

bool HookFunction(unsigned char* target, const unsigned char* prologue, std::size_t length, void* detour, void** next) {
    if (length < kShortJumpSize || length > 32) {
        return false;
    }

    if (std::memcmp(target, kJump, sizeof(kJump)) == 0) {
        // Another mod got here first: run our detour, then theirs.
        std::memcpy(next, target + sizeof(kJump), sizeof(*next));
        const auto* address = reinterpret_cast<const unsigned char*>(&detour);
        return WriteCode(target + sizeof(kJump), address, sizeof(detour));
    }

    if (IsShortJump(target)) {
        std::memcpy(next, target + 2, sizeof(*next));
        return WriteCode(target + 2, reinterpret_cast<const unsigned char*>(&detour), sizeof(detour));
    }

    if (std::memcmp(target, prologue, length) != 0) {
        return false;
    }
    auto* trampoline = static_cast<unsigned char*>(
        VirtualAlloc(nullptr, length + kJumpSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!trampoline) {
        return false;
    }
    std::memcpy(trampoline, target, length);
    WriteJump(trampoline + length, target + length);
    FlushInstructionCache(GetCurrentProcess(), trampoline, length + kJumpSize);
    *next = trampoline;

    unsigned char patch[32];
    std::memset(patch, 0x90, sizeof(patch));
    if (length >= kJumpSize) {
        WriteJump(patch, detour);
    } else {
        patch[0] = 0x48;
        patch[1] = 0xB8;
        std::memcpy(patch + 2, &detour, sizeof(detour));
        patch[10] = 0xFF;
        patch[11] = 0xE0;
    }
    if (!WriteCode(target, patch, length)) {
        VirtualFree(trampoline, 0, MEM_RELEASE);
        *next = nullptr;
        return false;
    }
    return true;
}

void InstallModList(void (*log)(const wchar_t* message)) {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);

    for (const Build& build : kBuilds) {
        if (nt->FileHeader.TimeDateStamp != build.time_date_stamp ||
            nt->OptionalHeader.SizeOfImage != build.size_of_image) {
            continue;
        }
        g_text_wrapped = reinterpret_cast<decltype(g_text_wrapped)>(base + build.text_wrapped);
        g_align_text = reinterpret_cast<decltype(g_align_text)>(base + build.align_text_to_frame_padding);
        g_get_num_game_versions =
            reinterpret_cast<decltype(g_get_num_game_versions)>(base + build.get_num_game_versions);
        if (HookFunction(base + build.menu_draw_item, build.prologue, build.prologue_length,
                         reinterpret_cast<void*>(&Detour), reinterpret_cast<void**>(&g_next))) {
            log(L"Mod list: shown in Settings > General > About.");
        } else {
            log(L"Mod list: the menu was changed by something else; the list will not be shown.");
        }
        return;
    }
    log(L"Mod list: unknown soh.exe; the list will not be shown.");
}

} // namespace soh_loader
