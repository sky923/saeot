#pragma once

#include <string>
#include <vector>

namespace saeot::i18n {

struct LanguageDescriptor {
    std::wstring code;        // e.g., "ko", "en", "ja", "zh-cn", "zh-tw"
    std::wstring displayName; // e.g., "한국어 (Korean)", "English", "日本語 (Japanese)", "简体中文 (Chinese)", "繁體中文 (台灣)"
    bool         external = false;
};

// Initializes built-in languages (ko, en, ja, zh-cn, zh-tw) and discovers external UTF-8 lang/*.lang files.
void Initialize();

// Reloads external *.lang files from <exe>\lang, %LOCALAPPDATA%\saeot\lang, %ProgramData%\saeot\lang.
void ReloadExternalLanguages();

// Sets active language ("auto", "ko", "en", or any loaded external language code).
// Returns the resolved active language code (e.g. "ko" or "en").
std::wstring SetLanguage(const std::wstring& langPref);

// Returns the configured preference ("auto", "ko", "en", ...) and the resolved active code ("ko", "en", ...).
std::wstring GetLanguagePreference();
std::wstring GetActiveLanguageCode();

// Returns all available languages (built-in ko/en + any discovered external *.lang files).
std::vector<LanguageDescriptor> GetAvailableLanguages();

// Translates a key into the active language (falls back to English, then key itself).
std::wstring Tr(const char* key);

// Formatted translation helper (printf-style %s/%d/%ld/%.2f using wide format string from Tr(key)).
std::wstring TrFmt(const char* key, ...);

// Loads an explicit .lang file directly (useful for testing or custom plugin language packs).
bool LoadLanguageFile(const std::wstring& filePath);

// Selects a localized literal across the 5 built-in languages (ko / en / ja / zh-cn / zh-tw), defaulting to English.
inline const wchar_t* Pick5(const std::wstring& langCode,
                            const wchar_t* ko,
                            const wchar_t* en,
                            const wchar_t* ja,
                            const wchar_t* zhCn,
                            const wchar_t* zhTw) noexcept {
    if (langCode == L"ko") return ko;
    if (langCode == L"ja") return ja;
    if (langCode == L"zh-tw" || langCode == L"zh-hk" || langCode == L"zh-mo" ||
        langCode.rfind(L"zh-hant", 0) == 0) return zhTw;
    if (langCode == L"zh-cn" || langCode == L"zh" || langCode.rfind(L"zh-", 0) == 0) return zhCn;
    return en;
}

inline const wchar_t* PickActive5(const wchar_t* ko,
                                  const wchar_t* en,
                                  const wchar_t* ja,
                                  const wchar_t* zhCn,
                                  const wchar_t* zhTw) {
    return Pick5(GetActiveLanguageCode(), ko, en, ja, zhCn, zhTw);
}

// Legacy 4-language helpers kept for backwards compatibility (routes zh-tw -> zhCn).
inline const wchar_t* Pick4(const std::wstring& langCode,
                            const wchar_t* ko,
                            const wchar_t* en,
                            const wchar_t* ja,
                            const wchar_t* zh) noexcept {
    return Pick5(langCode, ko, en, ja, zh, zh);
}

inline const wchar_t* PickActive4(const wchar_t* ko,
                                  const wchar_t* en,
                                  const wchar_t* ja,
                                  const wchar_t* zh) {
    return PickActive5(ko, en, ja, zh, zh);
}

} // namespace saeot::i18n
