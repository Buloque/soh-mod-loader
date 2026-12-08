// Runs the package loader on a game folder and prints each plugin found. Used by test_package_loader.py.
#include <fcntl.h>
#include <io.h>

#include <cstdio>

#include "package_loader.h"

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    _setmode(_fileno(stdout), _O_U8TEXT);
    const soh_loader::PackageLog log{[](const std::wstring& message) { std::wprintf(L"log %ls\n", message.c_str()); }};
    for (const auto& plugin : soh_loader::DiscoverPackagedPlugins(argv[1], log)) {
        std::wprintf(L"plugin %ls\n", plugin.filename().c_str());
    }
    return 0;
}
