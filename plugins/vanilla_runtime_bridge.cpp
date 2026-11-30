#include "vanilla_runtime_bridge.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

namespace vanilla_mkb {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ull;
constexpr std::uint64_t kFnvPrime = 1099511628211ull;

// Stage 2 deliberately ships no build-specific pattern. A pattern is only
// enabled after it has been derived from and reviewed against a known SoH build.
constexpr SignaturePattern kPatterns[] = {
    {"play_update", "", "", false},
    {"input_update", "", "", false},
    {"game_state_main", "", "", false},
};

std::wstring BaseName(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool ReadModuleHeaders(HMODULE module, const IMAGE_NT_HEADERS64** nt_headers,
                       const IMAGE_SECTION_HEADER** sections) {
    if (!module || !nt_headers || !sections) {
        return false;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        reinterpret_cast<const std::uint8_t*>(module) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return false;
    }

    *nt_headers = nt;
    *sections = IMAGE_FIRST_SECTION(nt);
    return true;
}

std::vector<std::uint8_t> ParsePattern(const char* pattern, const char* mask) {
    if (!pattern || !mask || pattern[0] == '\0' || mask[0] == '\0') {
        return {};
    }

    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 0; mask[i] != '\0'; ++i) {
        if (mask[i] == '?') {
            bytes.push_back(0);
            continue;
        }
        unsigned int value = 0;
        if (sscanf_s(pattern + (i * 2), "%2x", &value) != 1) {
            return {};
        }
        bytes.push_back(static_cast<std::uint8_t>(value));
    }
    return bytes;
}

bool Matches(const std::uint8_t* address, const std::vector<std::uint8_t>& bytes,
             const char* mask) {
    if (!address || bytes.empty() || !mask) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (mask[i] != '?' && address[i] != bytes[i]) {
            return false;
        }
    }
    return true;
}

std::uintptr_t FindPatternInText(HMODULE module, const IMAGE_NT_HEADERS64* nt,
                                 const IMAGE_SECTION_HEADER* sections,
                                 const SignaturePattern& signature) {
    const auto bytes = ParsePattern(signature.pattern, signature.mask);
    if (!signature.enabled || bytes.empty()) {
        return 0;
    }

    for (unsigned int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const auto& section = sections[i];
        if ((section.Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0 || section.SizeOfRawData < bytes.size()) {
            continue;
        }

        const auto* begin = reinterpret_cast<const std::uint8_t*>(module) + section.VirtualAddress;
        const std::size_t size = std::max<std::size_t>(section.SizeOfRawData, section.Misc.VirtualSize);
        if (size < bytes.size()) {
            continue;
        }

        for (std::size_t offset = 0; offset + bytes.size() <= size; ++offset) {
            if (Matches(begin + offset, bytes, signature.mask)) {
                return reinterpret_cast<std::uintptr_t>(begin + offset);
            }
        }
    }
    return 0;
}

bool IsReadableExecutableAddress(std::uintptr_t address) {
    if (address == 0) {
        return false;
    }
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) != sizeof(info)) {
        return false;
    }
    const DWORD executable = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return info.State == MEM_COMMIT && (info.Protect & executable) != 0;
}

} // namespace

RuntimeBridgeReport RuntimeBridge::Discover(HMODULE main_module) {
    report_ = {};
    if (!main_module) {
        return report_;
    }

    wchar_t path_buffer[MAX_PATH]{};
    const DWORD path_length = GetModuleFileNameW(main_module, path_buffer, MAX_PATH);
    if (path_length == 0 || path_length >= MAX_PATH) {
        return report_;
    }

    report_.module.path.assign(path_buffer, path_length);
    report_.module.file_name = BaseName(report_.module.path);

    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (GetFileAttributesExW(report_.module.path.c_str(), GetFileExInfoStandard, &attributes)) {
        ULARGE_INTEGER size{};
        size.HighPart = attributes.nFileSizeHigh;
        size.LowPart = attributes.nFileSizeLow;
        report_.module.file_size = size.QuadPart;
    }

    std::ifstream file(std::filesystem::path(report_.module.path), std::ios::binary);
    std::uint64_t hash = kFnvOffset;
    char buffer[64 * 1024];
    while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0) {
        for (std::streamsize i = 0; i < file.gcount(); ++i) {
            hash ^= static_cast<std::uint8_t>(buffer[i]);
            hash *= kFnvPrime;
        }
    }
    report_.module.file_hash_fnv1a64 = hash;

    const IMAGE_NT_HEADERS64* nt = nullptr;
    const IMAGE_SECTION_HEADER* sections = nullptr;
    if (!ReadModuleHeaders(main_module, &nt, &sections)) {
        return report_;
    }
    report_.module.image_base = reinterpret_cast<std::uintptr_t>(main_module);
    report_.module.image_size = nt->OptionalHeader.SizeOfImage;

    // A build is unsupported until reviewed signatures are added. This prevents
    // accidental compatibility claims and keeps the scanner observational.
    report_.supported_build = false;
    for (const auto& pattern : kPatterns) {
        SignatureMatch match{};
        match.name = pattern.name;
        match.address = FindPatternInText(main_module, nt, sections, pattern);
        match.found = match.address != 0;
        match.validated = match.found && IsReadableExecutableAddress(match.address);
        report_.signatures.push_back(std::move(match));
    }
    report_.ready = report_.supported_build && !report_.signatures.empty() &&
                    std::all_of(report_.signatures.begin(), report_.signatures.end(),
                                [](const SignatureMatch& match) { return match.validated; });
    return report_;
}

std::wstring FormatFingerprint(const ModuleFingerprint& fingerprint) {
    std::wostringstream out;
    out << L"path=" << fingerprint.path << L";file=" << fingerprint.file_name
        << L";size=" << fingerprint.file_size << L";fnv1a64=0x" << std::hex
        << std::setw(16) << std::setfill(L'0') << fingerprint.file_hash_fnv1a64
        << L";image_base=0x" << fingerprint.image_base << L";image_size="
        << std::dec << fingerprint.image_size;
    return out.str();
}

std::wstring FormatSignatureMatch(const SignatureMatch& match) {
    std::wostringstream out;
    out << L"name=" << std::wstring(match.name.begin(), match.name.end())
        << L";found=" << (match.found ? L"true" : L"false")
        << L";validated=" << (match.validated ? L"true" : L"false")
        << L";address=0x" << std::hex << match.address;
    return out.str();
}

} // namespace vanilla_mkb
