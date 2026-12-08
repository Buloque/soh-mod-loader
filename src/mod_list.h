#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>

// Draws "MOD LOADED:" and the names in SOH_MODLOADER_MODS at the end of Esc > Settings > General > About.
// This is the only part of the loader that depends on the game's build: on an unknown soh.exe it does nothing.
namespace soh_loader {

// Widget types of the game's menu (WidgetType in MenuTypes.h) that the About section uses.
constexpr int kWidgetSeparatorText = 16;
constexpr int kWidgetText = 17;

// Follows the widgets as the menu draws them and tells when the last one of the About section was drawn.
class AboutTracker {
public:
    // Returns true when the list must be drawn right after this widget.
    bool OnWidget(const char* name, int type, std::uint32_t game_versions);

private:
    int state_ = 0;
    std::uint32_t remaining_ = 0;
    // Vanilla Mouse/Keyboard 0.5.0 and older draw the list themselves. Once seen, the loader stays quiet.
    bool drawn_by_a_mod_ = false;
};

// Writes a jump to detour at the start of target and returns in next what the detour must call.
// Works on the original bytes (prologue) or on top of the jump another mod already wrote there
// (ff 25 00 00 00 00 <address>). Anything else is left alone and returns false.
bool HookFunction(unsigned char* target, const unsigned char* prologue, std::size_t length, void* detour, void** next);

// Call after every plugin was initialized and before the game starts.
void InstallModList(void (*log)(const wchar_t* message));

} // namespace soh_loader
