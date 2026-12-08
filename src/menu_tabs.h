#pragma once

#include "soh_menu_api.h"

// The loader side of include/soh_menu_api.h: keeps what the plugins registered and builds it into the game's menu.
// It passes std::string and std::function to the game, so this DLL must be built with the game's runtime (/MT).
namespace soh_loader {

// Call before the plugins are loaded. Without this call the API answers "unavailable".
void OpenMenuRegistration(void (*log)(const wchar_t* message));

// Call after the plugins and before the game starts: closes the registration and hooks the game, if needed.
void InstallMenuTabs();

// The checks behind add_page and the saved values, apart from the game so they can be tested.
bool RegisterPage(const char* tab, const char* page, SohMenuFn draw, void* user);
bool IsValidKey(const char* name);

// Behind notify: checks and keeps a copy until the next frame.
bool QueueNotification(const SohNotification* notification);

} // namespace soh_loader
