#pragma once

#include "saeot_shared.h"
#include <string>
#include <vector>

namespace saeot {

struct SaeotGeneralSettings {
    bool         enabled  = true;
    std::wstring language = L"auto"; // "auto", "ko", "en", or any lang/*.lang code
};

// System shared data dir (%ProgramData%\saeot) and user-writable data dir (%LOCALAPPDATA%\saeot)
std::wstring GetSaeotDataDir();
std::wstring GetSaeotUserDataDir();
std::wstring GetDefaultConfigPath();
std::wstring GetCurrentProcessNameLower();
std::wstring GetExecutableDirectory();

// Loads/saves rendering config + general settings (enabled, language) with dual-location
// persistence so standard users and elevated services always preserve settings across restarts!
bool LoadConfigFromIni(
    const std::wstring& iniPath,
    SaeotConfig& outConfig,
    std::vector<std::wstring>* outUserExclusions = nullptr,
    SaeotGeneralSettings* outGeneral = nullptr);

bool SaveConfigToIni(
    const std::wstring& iniPath,
    const SaeotConfig& config,
    const std::vector<std::wstring>& userExclusions = {},
    const SaeotGeneralSettings* general = nullptr);

// Convenience helpers for persisting active toggle & language across restarts
bool SaveEnabledStateToIni(bool enabled);
bool SaveLanguageToIni(const std::wstring& langPref);
std::wstring LoadLanguageFromIni();

// Resets all font/pixel/rendering parameters to factory defaults (macOS Sequoia · Grayscale)
// while preserving the user's selected UI language and exclusions.
SaeotConfig ResetConfigToDefaults(bool saveToDisk = true);

// Returns true if the process name (case-insensitive, basename like "dwm.exe") must never be hooked/injected.
bool IsMandatoryExcludedProcess(const std::wstring& procNameLower);
bool IsProcessExcluded(const std::wstring& procNameLower, const std::vector<std::wstring>& userExclusions);

// Localized display names (powered by saeot::i18n)
std::wstring PresetToName(SaeotPreset preset);
std::wstring RenderModeToName(SaeotRenderMode mode);
std::wstring HintingModeToName(SaeotHintingMode mode);
std::wstring LcdFilterModeToName(SaeotLcdFilterMode mode);

// Descriptor for an installed system/user font file containing an embedded bitmap (EBDT/EBLC/bdat) table.
struct EbdtFontInfo {
    std::wstring fileName;
    std::wstring fullPath;
    uint32_t     subFaceCount = 1;
    bool         hasEbdt      = false;
    bool         hasEblc      = false;
};

// Fast header-only inspection of a TTF/OTF/TTC file for non-color embedded bitmap tables (EBDT/EBLC/bdat).
bool InspectFontFileForEbdt(const std::wstring& filePath, EbdtFontInfo* outInfo = nullptr);

// Scans installed system (C:\Windows\Fonts) and user (%LOCALAPPDATA%\Microsoft\Windows\Fonts) fonts
// and returns all fonts containing EBDT/EBLC/bdat embedded bitmap tables (excluding color emoji fonts).
std::vector<EbdtFontInfo> EnumerateSystemEbdtFonts();

} // namespace saeot
