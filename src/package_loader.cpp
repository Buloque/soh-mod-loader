#include "package_loader.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "miniz.h"

namespace soh_loader {
namespace {

void Log(const PackageLog& logger, const std::wstring& message) {
    if (logger.write) {
        logger.write(message);
    }
}

std::wstring Utf8ToWide(const char* text) {
    if (!text || !*text) {
        return {};
    }

    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (size <= 0) {
        const int fallback_size = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
        if (fallback_size <= 0) return {};
        std::wstring result(static_cast<size_t>(fallback_size - 1), L'\0');
        MultiByteToWideChar(CP_ACP, 0, text, -1, result.data(), fallback_size);
        return result;
    }

    std::wstring result(static_cast<size_t>(size - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), size);
    return result;
}

bool IsSafeZipEntry(const std::filesystem::path& relative) {
    if (relative.empty() || relative.is_absolute() || relative.has_root_name()) {
        return false;
    }

    for (const auto& component : relative) {
        const std::wstring part = component.wstring();
        if (part.empty() || part == L"." || part == L".." || part.find(L':') != std::wstring::npos) {
            return false;
        }
    }
    return true;
}

bool IsDirectoryEntry(const mz_zip_archive_file_stat& stat) {
    const std::string name(stat.m_filename ? stat.m_filename : "");
    return !name.empty() && (name.back() == '/' || name.back() == '\\');
}

bool ExtractPackage(
    const std::filesystem::path& archive,
    const std::filesystem::path& destination,
    const PackageLog& logger
) {
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_file(&zip, archive.string().c_str(), 0)) {
        Log(logger, L"Could not open mod package: " + archive.filename().wstring());
        return false;
    }

    const mz_uint file_count = mz_zip_reader_get_num_files(&zip);
    bool ok = true;
    for (mz_uint index = 0; index < file_count; ++index) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&zip, index, &stat)) {
            ok = false;
            break;
        }

        const std::wstring entry_name = Utf8ToWide(stat.m_filename);
        const std::filesystem::path relative(entry_name);
        if (!IsSafeZipEntry(relative)) {
            Log(logger, L"Rejected unsafe path in mod package: " + archive.filename().wstring());
            ok = false;
            break;
        }

        const std::filesystem::path output = destination / relative;
        std::error_code error;
        if (IsDirectoryEntry(stat)) {
            std::filesystem::create_directories(output, error);
        } else {
            std::filesystem::create_directories(output.parent_path(), error);
            if (!error && !mz_zip_reader_extract_to_file(&zip, index, output.string().c_str(), 0)) {
                error = std::make_error_code(std::errc::io_error);
            }
        }

        if (error) {
            Log(logger, L"Could not extract mod package: " + archive.filename().wstring());
            ok = false;
            break;
        }
    }

    mz_zip_reader_end(&zip);
    if (!ok) {
        std::error_code ignored;
        std::filesystem::remove_all(destination, ignored);
    }
    return ok;
}

std::wstring MakeCacheName(const std::filesystem::path& archive) {
    std::error_code error;
    const auto size = std::filesystem::file_size(archive, error);
    const auto timestamp = std::filesystem::last_write_time(archive, error).time_since_epoch().count();
    const std::wstring raw = archive.filename().wstring() + L"_" + std::to_wstring(size) + L"_" + std::to_wstring(timestamp);

    std::wstring safe;
    for (const wchar_t character : raw) {
        if (std::iswalnum(character) || character == L'-' || character == L'_') {
            safe.push_back(character);
        } else {
            safe.push_back(L'_');
        }
    }
    return safe;
}

} // namespace

std::vector<std::filesystem::path> DiscoverPackagedPlugins(
    const std::filesystem::path& game_directory,
    const PackageLog& logger
) {
    const std::filesystem::path package_directory = game_directory / L"mods";
    const std::filesystem::path cache_directory = game_directory / L".soh-mod-loader" / L"packages";

    std::error_code error;
    std::filesystem::create_directories(package_directory, error);
    if (error) {
        Log(logger, L"Could not create the mods directory.");
        return {};
    }
    std::filesystem::remove_all(cache_directory, error);
    std::filesystem::create_directories(cache_directory, error);
    if (error) {
        Log(logger, L"Could not create the mod package cache.");
        return {};
    }

    std::vector<std::filesystem::path> archives;
    for (const auto& entry : std::filesystem::directory_iterator(package_directory, error)) {
        if (error) break;
        if (entry.is_regular_file(error) && entry.path().extension() == L".zip") {
            archives.push_back(entry.path());
        }
    }
    std::sort(archives.begin(), archives.end());

    std::vector<std::filesystem::path> plugins;
    for (const auto& archive : archives) {
        const std::filesystem::path extracted = cache_directory / MakeCacheName(archive);
        if (!ExtractPackage(archive, extracted, logger)) {
            continue;
        }

        const std::filesystem::path plugin_directory = extracted / L"plugins";
        if (!std::filesystem::exists(plugin_directory, error)) {
            Log(logger, L"Package has no plugins directory: " + archive.filename().wstring());
            continue;
        }

        std::vector<std::filesystem::path> package_plugins;
        for (const auto& entry : std::filesystem::directory_iterator(plugin_directory, error)) {
            if (error) break;
            if (entry.is_regular_file(error) && entry.path().extension() == L".dll") {
                package_plugins.push_back(entry.path());
            }
        }
        std::sort(package_plugins.begin(), package_plugins.end());
        plugins.insert(plugins.end(), package_plugins.begin(), package_plugins.end());
        Log(logger, L"Extracted mod package: " + archive.filename().wstring());
    }

    return plugins;
}

} // namespace soh_loader
