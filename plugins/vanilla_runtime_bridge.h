#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vanilla_mkb {

struct ModuleFingerprint {
    std::wstring path;
    std::wstring file_name;
    std::uint64_t file_size = 0;
    std::uint64_t file_hash_fnv1a64 = 0;
    std::uint32_t pe_timestamp = 0;
    std::uintptr_t image_base = 0;
    std::size_t image_size = 0;
};

struct SignaturePattern {
    const char* name;
    const char* pattern;
    const char* mask;
    bool enabled;
};

struct SignatureMatch {
    std::string name;
    std::uintptr_t address = 0;
    bool found = false;
    bool validated = false;
};

struct RuntimeBridgeReport {
    ModuleFingerprint module;
    std::vector<SignatureMatch> signatures;
    bool supported_build = false;
    bool ready = false;
};

struct ShadowObserverReport {
    bool build_match = false;
    bool signatures_reviewed = false;
    bool attached = false;
    const char* reason = "not_initialized";
};

// This bridge is intentionally read-only in stage 5. It discovers and validates
// executable locations but does not install hooks or dereference SoH structures.
class RuntimeBridge final {
public:
    RuntimeBridge() = default;

    RuntimeBridgeReport Discover(HMODULE main_module);
    const RuntimeBridgeReport& report() const { return report_; }

    // Stage 5 remains non-invasive: this reports whether an observer could be
    // attached, but never writes SoH memory or changes an input field.
    ShadowObserverReport PrepareShadowObserver() const;

private:
    RuntimeBridgeReport report_;
};

std::wstring FormatFingerprint(const ModuleFingerprint& fingerprint);
std::wstring FormatSignatureMatch(const SignatureMatch& match);
std::wstring FormatShadowObserver(const ShadowObserverReport& shadow);

} // namespace vanilla_mkb
