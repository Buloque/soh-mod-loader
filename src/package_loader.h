#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace soh_loader {

struct PackageLog {
    void (*write)(const std::wstring& message);
};

// Extrai mods/*.zip com validação contra Zip Slip e retorna os plugins DLL
// encontrados em ordem determinística. O diretório de cache é recriado a cada
// inicialização para evitar executar arquivos antigos de um pacote substituído.
std::vector<std::filesystem::path> DiscoverPackagedPlugins(
    const std::filesystem::path& game_directory,
    const PackageLog& log
);

} // namespace soh_loader
