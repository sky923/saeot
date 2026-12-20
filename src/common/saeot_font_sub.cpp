#include "saeot_font_sub.h"
#include "saeot_config.h"
#include "saeot_safety.h"
#include "saeot_symbols_font.h"

#include <dwrite.h>
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace saeot {

namespace {

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::wstring EscapeIniValue(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        if (c == L'\r' || c == L'\n') continue;
        out.push_back(c);
    }
    return TrimFontName(out);
}

// Well-known bilingual Windows/CJK font aliases so specifying e.g. "굴림" also matches "Gulim"
// and specifying "맑은 고딕" also matches "Malgun Gothic" across GDI & DirectWrite!
struct FontAliasGroup {
    const wchar_t* a;
    const wchar_t* b;
};

static constexpr FontAliasGroup kBilingualFontAliases[] = {
    { L"맑은 고딕",        L"Malgun Gothic" },
    { L"굴림",             L"Gulim" },
    { L"굴림체",           L"GulimChe" },
    { L"돋움",             L"Dotum" },
    { L"돋움체",           L"DotumChe" },
    { L"바탕",             L"Batang" },
    { L"바탕체",           L"BatangChe" },
    { L"궁서",             L"Gungsuh" },
    { L"궁서체",           L"GungsuhChe" },
    { L"나눔고딕",         L"NanumGothic" },
    { L"나눔명조",         L"NanumMyeongjo" },
    { L"나눔바른고딕",     L"NanumBarunGothic" },
    { L"나눔스퀘어",       L"NanumSquare" },
    { L"나눔고딕코딩",     L"NanumGothicCoding" },
    { L"프리텐다드",       L"Pretendard" },
    { L"메이리오",         L"Meiryo" },
    { L"メイリオ",         L"Meiryo" },
    { L"游ゴシック",       L"Yu Gothic" },
    { L"游明朝",           L"Yu Mincho" },
    { L"ＭＳ ゴシック",    L"MS Gothic" },
    { L"ＭＳ Ｐゴシック",  L"MS PGothic" },
    { L"ＭＳ 明朝",        L"MS Mincho" },
    { L"ＭＳ Ｐ明朝",      L"MS PMincho" },
    { L"微软雅黑",         L"Microsoft YaHei" },
    { L"微軟正黑體",       L"Microsoft JhengHei" },
    { L"宋体",             L"SimSun" },
    { L"新宋体",           L"NSimSun" },
    { L"黑体",             L"SimHei" },
    { L"細明體",           L"MingLiU" },
    { L"新細明體",         L"PMingLiU" },
    { L"애플산돌고딕네오", L"Apple SD Gothic Neo" },
    { L"애플명조",         L"AppleMyungjo" },
};

void CollectAliasesForLower(const std::wstring& lower, std::vector<std::wstring>& outAliases) {
    outAliases.push_back(lower);
    for (const auto& pair : kBilingualFontAliases) {
        std::wstring la = ToLowerW(pair.a);
        std::wstring lb = ToLowerW(pair.b);
        if (lower == la) {
            outAliases.push_back(std::move(lb));
        } else if (lower == lb) {
            outAliases.push_back(std::move(la));
        }
    }
}

// ============================================================================
// Installed System Font Catalog (GDI EnumFontFamiliesExW + DirectWrite localized names)
// ============================================================================
struct InstalledFontCatalog {
    std::vector<std::wstring> displayNames;                  // Sorted deduplicated names for UI autocomplete
    std::unordered_map<std::wstring, std::wstring> lowerToCanonical; // lower(any localized/EN name) -> canonical name
    std::unordered_map<std::wstring, uint8_t>      lowerToPitchFam;  // lower -> GDI lfPitchAndFamily
    bool loaded = false;
};

std::mutex g_catalogMutex;
InstalledFontCatalog g_catalog;
thread_local int t_catalogBuildDepth = 0;
thread_local int t_runtimeCompileDepth = 0;

struct ScopedTlsDepth {
    int& depth;
    explicit ScopedTlsDepth(int& d) noexcept : depth(d) { ++depth; }
    ~ScopedTlsDepth() noexcept { --depth; }
    ScopedTlsDepth(const ScopedTlsDepth&) = delete;
    ScopedTlsDepth& operator=(const ScopedTlsDepth&) = delete;
};

bool IsInternalOrHiddenFontName(const std::wstring& name) {
    if (name.empty() || name[0] == L'@') return true;
    if (_wcsicmp(name.c_str(), kSaeotSymbolsFamilyName) == 0) return true;
    std::wstring low = ToLowerW(name);
    if (low.find(L"(saeot)") != std::wstring::npos) return true;
    return false;
}

int CALLBACK EnumFontCatalogProc(
    const LOGFONTW* lpelfe,
    const TEXTMETRICW* /*lpntme*/,
    DWORD fontType,
    LPARAM lParam)
{
    if (!lpelfe || !lParam) return 1;
    // Include TrueType & OpenType outline fonts (skip pure 1980s raster .fon fonts unless needed)
    if ((fontType & TRUETYPE_FONTTYPE) == 0) return 1;

    std::wstring face(lpelfe->lfFaceName, wcsnlen(lpelfe->lfFaceName, LF_FACESIZE));
    face = TrimFontName(face);
    if (IsInternalOrHiddenFontName(face)) return 1;

    auto* cat = reinterpret_cast<InstalledFontCatalog*>(lParam);
    std::wstring low = ToLowerW(face);
    if (cat->lowerToCanonical.find(low) == cat->lowerToCanonical.end()) {
        cat->lowerToCanonical.emplace(low, face);
        cat->displayNames.push_back(face);
    }
    cat->lowerToPitchFam[low] = lpelfe->lfPitchAndFamily;
    return 1;
}

void AugmentCatalogWithDirectWriteLocalizedNames(InstalledFontCatalog& cat) {
    using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    HMODULE hDw = GetModuleHandleW(L"dwrite.dll");
    bool loadedHere = false;
    if (!hDw) {
        hDw = LoadLibraryW(L"dwrite.dll");
        loadedHere = (hDw != nullptr);
    }
    if (!hDw) return;

    auto pCreate = reinterpret_cast<FnDWriteCreateFactory>(GetProcAddress(hDw, "DWriteCreateFactory"));
    if (pCreate) {
        IUnknown* unk = nullptr;
        if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &unk)) && unk) {
            IDWriteFactory* fac = nullptr;
            if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac))) && fac) {
                IDWriteFontCollection* sysCol = nullptr;
                if (SUCCEEDED(fac->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
                    const UINT32 count = sysCol->GetFontFamilyCount();
                    for (UINT32 i = 0; i < count; ++i) {
                        IDWriteFontFamily* fam = nullptr;
                        if (SUCCEEDED(sysCol->GetFontFamily(i, &fam)) && fam) {
                            IDWriteLocalizedStrings* names = nullptr;
                            if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                const UINT32 nameCount = names->GetCount();
                                std::wstring preferredName;
                                std::vector<std::wstring> allLocaleNames;
                                allLocaleNames.reserve(nameCount);

                                // Prefer en-us or user-default locale as canonical if not yet in GDI map
                                UINT32 enIdx = 0;
                                BOOL hasEn = FALSE;
                                if (SUCCEEDED(names->FindLocaleName(L"en-us", &enIdx, &hasEn)) && hasEn) {
                                    UINT32 len = 0;
                                    if (SUCCEEDED(names->GetStringLength(enIdx, &len)) && len > 0 && len < 128) {
                                        preferredName.resize(len + 1u, L'\0');
                                        if (SUCCEEDED(names->GetString(enIdx, preferredName.data(), len + 1u))) {
                                            preferredName.resize(len);
                                            preferredName = TrimFontName(preferredName);
                                        } else {
                                            preferredName.clear();
                                        }
                                    }
                                }

                                for (UINT32 k = 0; k < nameCount; ++k) {
                                    UINT32 len = 0;
                                    if (SUCCEEDED(names->GetStringLength(k, &len)) && len > 0 && len < 128) {
                                        std::wstring nm(len + 1u, L'\0');
                                        if (SUCCEEDED(names->GetString(k, nm.data(), len + 1u))) {
                                            nm.resize(len);
                                            nm = TrimFontName(nm);
                                            if (!IsInternalOrHiddenFontName(nm)) {
                                                allLocaleNames.push_back(nm);
                                                if (preferredName.empty()) preferredName = nm;
                                            }
                                        }
                                    }
                                }

                                if (!preferredName.empty() && !IsInternalOrHiddenFontName(preferredName)) {
                                    // Pick an already-present GDI name if any alias matched, else preferredName
                                    std::wstring canonical = preferredName;
                                    for (const auto& nm : allLocaleNames) {
                                        auto it = cat.lowerToCanonical.find(ToLowerW(nm));
                                        if (it != cat.lowerToCanonical.end()) {
                                            canonical = it->second;
                                            break;
                                        }
                                    }
                                    for (const auto& nm : allLocaleNames) {
                                        std::wstring low = ToLowerW(nm);
                                        if (cat.lowerToCanonical.find(low) == cat.lowerToCanonical.end()) {
                                            cat.lowerToCanonical.emplace(low, nm);
                                            cat.displayNames.push_back(nm);
                                        }
                                    }
                                    // Also ensure bilingual aliases resolve cleanly
                                    std::vector<std::wstring> extraAliases;
                                    CollectAliasesForLower(ToLowerW(canonical), extraAliases);
                                    for (const auto& al : extraAliases) {
                                        if (cat.lowerToCanonical.find(al) == cat.lowerToCanonical.end()) {
                                            cat.lowerToCanonical.emplace(al, canonical);
                                        }
                                    }
                                }
                                names->Release();
                            }
                            fam->Release();
                        }
                    }
                    sysCol->Release();
                }
                fac->Release();
            }
            unk->Release();
        }
    }
    if (loadedHere) {
        FreeLibrary(hDw);
    }
}

// Builds the installed font catalog strictly OUTSIDE g_catalogMutex with a thread-local
// reentrancy guard so GDI/DirectWrite hooks triggered by EnumFontFamiliesExW or DWriteCreateFactory
// can NEVER re-enter or self-deadlock g_catalogMutex!
void EnsureCatalogLoaded(bool forceRefresh) {
    if (t_catalogBuildDepth > 0) return;

    if (!forceRefresh) {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) return;
    }

    ScopedTlsDepth buildGuard(t_catalogBuildDepth);
    InstalledFontCatalog fresh;
    HDC hdc = CreateCompatibleDC(nullptr);
    if (hdc) {
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        EnumFontFamiliesExW(hdc, &lf, &EnumFontCatalogProc, reinterpret_cast<LPARAM>(&fresh), 0);
        DeleteDC(hdc);
    }

    AugmentCatalogWithDirectWriteLocalizedNames(fresh);

    // Ensure every bilingual alias of any installed GDI font also maps in lowerToCanonical
    std::vector<std::pair<std::wstring, std::wstring>> aliasAdds;
    for (const auto& kv : fresh.lowerToCanonical) {
        std::vector<std::wstring> als;
        CollectAliasesForLower(kv.first, als);
        for (const auto& a : als) {
            if (fresh.lowerToCanonical.find(a) == fresh.lowerToCanonical.end()) {
                aliasAdds.emplace_back(a, kv.second);
            }
        }
    }
    for (auto& p : aliasAdds) {
        fresh.lowerToCanonical.emplace(std::move(p.first), std::move(p.second));
    }

    // Deduplicate & sort displayNames case-insensitively
    std::sort(fresh.displayNames.begin(), fresh.displayNames.end(),
        [](const std::wstring& a, const std::wstring& b) {
            int cmp = _wcsicmp(a.c_str(), b.c_str());
            return cmp != 0 ? (cmp < 0) : (a < b);
        });
    fresh.displayNames.erase(
        std::unique(fresh.displayNames.begin(), fresh.displayNames.end(),
            [](const std::wstring& a, const std::wstring& b) {
                return _wcsicmp(a.c_str(), b.c_str()) == 0;
            }),
        fresh.displayNames.end());

    fresh.loaded = true;
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (forceRefresh || !g_catalog.loaded) {
            g_catalog = std::move(fresh);
        }
    }
}

bool GetFileLastWriteTime(const std::wstring& path, ULONGLONG& outFt) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) ||
        (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return false;
    }
    outFt = (static_cast<ULONGLONG>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
            static_cast<ULONGLONG>(fad.ftLastWriteTime.dwLowDateTime);
    return true;
}

bool WriteUtf8FileAtomic(const std::wstring& path, const std::string& content) {
    if (path.empty()) return false;
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirectoryW(path.substr(0, slash).c_str(), nullptr);
    }

    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = path + tmpSuffix;

    auto writeDirect = [&](const std::wstring& dst) -> bool {
        HANDLE hFile = CreateFileW(dst.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const BOOL ok = WriteFile(hFile, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
        CloseHandle(hFile);
        return ok != FALSE && written == content.size();
    };

    if (writeDirect(tmpPath)) {
        GrantAppContainerReadExecuteAcl(tmpPath);
        if (MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            GrantAppContainerReadExecuteAcl(path);
            return true;
        }
        DeleteFileW(tmpPath.c_str());
    }

    if (writeDirect(path)) {
        GrantAppContainerReadExecuteAcl(path);
        return true;
    }
    return false;
}

bool ReadUtf8FileAll(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hFile, &sz) || sz.QuadPart < 0 || sz.QuadPart > 4LL * 1024LL * 1024LL) {
        CloseHandle(hFile);
        return false;
    }

    out.resize(static_cast<size_t>(sz.QuadPart));
    if (!out.empty()) {
        DWORD read = 0;
        if (!ReadFile(hFile, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) || read != out.size()) {
            CloseHandle(hFile);
            out.clear();
            return false;
        }
    }
    CloseHandle(hFile);
    return true;
}

std::string SerializeFontSubSettingsUtf8(const FontSubstitutionSettings& s) {
    std::wstring buf;
    buf.reserve(768 + s.rules.size() * 128);
    buf += L"[General]\r\n";
    buf += L"Enabled=" + std::wstring(s.enabled ? L"1" : L"0") + L"\r\n";
    buf += L"CommonStyleEnabled=" + std::wstring(s.commonStyleEnabled ? L"1" : L"0") + L"\r\n";
    buf += L"SansSerif=" + EscapeIniValue(s.sansSerifFont) + L"\r\n";
    buf += L"Serif=" + EscapeIniValue(s.serifFont) + L"\r\n";
    buf += L"FixedWidth=" + EscapeIniValue(s.fixedWidthFont) + L"\r\n";
    buf += L"RuleCount=" + std::to_wstring(s.rules.size()) + L"\r\n";

    buf += L"\r\n[WindowsUI]\r\n";
    buf += L"Enabled=" + std::wstring(s.winUi.enabled ? L"1" : L"0") + L"\r\n";
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto c = static_cast<WinUiFontComponent>(i);
        buf += std::wstring(WinUiComponentToIniKey(c)) + L"=" + EscapeIniValue(s.winUi.fonts[i]) + L"\r\n";
    }

    for (size_t i = 0; i < s.rules.size(); ++i) {
        const auto& r = s.rules[i];
        buf += L"\r\n[Rule" + std::to_wstring(i) + L"]\r\n";
        buf += L"Target=" + EscapeIniValue(r.target) + L"\r\n";
        buf += L"SourceCount=" + std::to_wstring(r.sources.size()) + L"\r\n";
        for (size_t j = 0; j < r.sources.size(); ++j) {
            buf += L"Source" + std::to_wstring(j) + L"=" + EscapeIniValue(r.sources[j]) + L"\r\n";
        }
    }
    return WideToUtf8(buf);
}

bool ParseFontSubSettingsUtf8(const std::string& raw, FontSubstitutionSettings& out) {
    out = FontSubstitutionSettings{};
    size_t start = 0;
    if (raw.size() >= 3 &&
        static_cast<uint8_t>(raw[0]) == 0xEF &&
        static_cast<uint8_t>(raw[1]) == 0xBB &&
        static_cast<uint8_t>(raw[2]) == 0xBF) {
        start = 3;
    }

    std::wstring text = Utf8ToWide(raw.substr(start));
    std::wstring curSection;
    size_t declaredRules = 0;

    auto ensureRuleSlot = [&](size_t idx) -> FontSubstitutionRule* {
        if (idx >= 512u) return nullptr;
        if (out.rules.size() <= idx) out.rules.resize(idx + 1u);
        return &out.rules[idx];
    };

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? (text.size() + 1u) : (nl + 1u);

        if (!line.empty() && line.back() == L'\r') line.pop_back();
        line = TrimFontName(line);
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;

        if (line.front() == L'[' && line.back() == L']') {
            curSection = TrimFontName(line.substr(1, line.size() - 2));
            continue;
        }

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = TrimFontName(line.substr(0, eq));
        std::wstring val = TrimFontName(line.substr(eq + 1));

        if (_wcsicmp(curSection.c_str(), L"General") == 0) {
            if (_wcsicmp(key.c_str(), L"Enabled") == 0) {
                out.enabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"CommonStyleEnabled") == 0) {
                out.commonStyleEnabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"SansSerif") == 0) {
                out.sansSerifFont = val;
            } else if (_wcsicmp(key.c_str(), L"Serif") == 0) {
                out.serifFont = val;
            } else if (_wcsicmp(key.c_str(), L"FixedWidth") == 0) {
                out.fixedWidthFont = val;
            } else if (_wcsicmp(key.c_str(), L"RuleCount") == 0) {
                long n = wcstol(val.c_str(), nullptr, 10);
                if (n > 0 && n <= 512) {
                    declaredRules = static_cast<size_t>(n);
                    if (out.rules.size() < declaredRules) out.rules.resize(declaredRules);
                }
            }
        } else if (_wcsicmp(curSection.c_str(), L"WindowsUI") == 0) {
            if (_wcsicmp(key.c_str(), L"Enabled") == 0) {
                out.winUi.enabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else {
                WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                if (ParseWinUiComponentKey(key, comp)) {
                    out.winUi.At(comp) = val;
                }
            }
        } else if (curSection.size() > 4 && _wcsnicmp(curSection.c_str(), L"Rule", 4) == 0) {
            wchar_t* endPtr = nullptr;
            long rIdx = wcstol(curSection.c_str() + 4, &endPtr, 10);
            if (endPtr && *endPtr == L'\0' && rIdx >= 0 && rIdx < 512) {
                FontSubstitutionRule* rule = ensureRuleSlot(static_cast<size_t>(rIdx));
                if (!rule) continue;
                if (_wcsicmp(key.c_str(), L"Target") == 0) {
                    rule->target = val;
                } else if (key.size() > 6 && _wcsnicmp(key.c_str(), L"Source", 6) == 0 &&
                           _wcsicmp(key.c_str(), L"SourceCount") != 0) {
                    wchar_t* sEnd = nullptr;
                    long sIdx = wcstol(key.c_str() + 6, &sEnd, 10);
                    if (sEnd && *sEnd == L'\0' && sIdx >= 0 && sIdx < 256 && !val.empty()) {
                        if (rule->sources.size() <= static_cast<size_t>(sIdx)) {
                            rule->sources.resize(static_cast<size_t>(sIdx) + 1u);
                        }
                        rule->sources[static_cast<size_t>(sIdx)] = val;
                    }
                }
            }
        }
    }

    if (declaredRules > 0 && out.rules.size() > declaredRules) {
        out.rules.resize(declaredRules);
    }
    // Compact any blank source entries inside rules
    for (auto& r : out.rules) {
        r.sources.erase(
            std::remove_if(r.sources.begin(), r.sources.end(),
                [](const std::wstring& s) { return TrimFontName(s).empty(); }),
            r.sources.end());
    }
    return true;
}

// ============================================================================
// Runtime Compiled Substitution Table (Lock-free generation fast path for hooks)
// Priority Order (Strict):
//   1. Custom Font Group Rules (highest)
//   2. Windows UI System Font Replacement (middle)
//   3. Common Style Font Replacement (lowest)
// ============================================================================
struct CompiledCustomMatch {
    std::wstring target;    // Canonical installed target (empty = explicit system default)
    size_t       ruleIndex = 0;
};

struct CompiledSlotTarget {
    bool         configuredAndInstalled = false; // True if user set an installed font (even if custom rule cleared it!)
    std::wstring effectiveTarget;                // Final canonical target after 1st-priority Custom Rule override
};

struct CompiledRuntimeFontSub {
    bool enabled = false;
    bool winUiEnabled = false;
    bool commonStyleEnabled = false;
    CompiledSlotTarget winUiSlots[kWinUiFontComponentCount];
    CompiledSlotTarget sansSlot;
    CompiledSlotTarget serifSlot;
    CompiledSlotTarget fixedSlot;
    std::unordered_map<std::wstring, CompiledCustomMatch> customSourceToTarget;
    std::unordered_set<std::wstring> nativeSystemFacesLower; // OS native UI faces (e.g. Segoe UI, 맑은 고딕/Malgun Gothic, Yu Gothic UI)
    std::unordered_set<std::wstring> nativeDialogFacesLower; // Legacy Win32 dialog faces (MS Shell Dlg/2, Tahoma, MS Sans Serif, OS ShellDlg e.g. 굴림)
    bool hasAnyEffectiveRule = false;
    bool hasAnyEffectiveWinUiOrCustom = false;
};

std::mutex g_runtimeMutex;
std::shared_ptr<const CompiledRuntimeFontSub> g_runtimeCompiled;
std::atomic<LONG> g_runtimeCachedGen{ -999999 };
std::atomic<bool> g_runtimeHasEffective{ false };
std::atomic<bool> g_runtimeHasWinUiEffective{ false };
std::atomic<bool> g_runtimeBypassOverride{ false };
std::atomic<bool> g_runtimeBypassInit{ false };
std::atomic<bool> g_runtimeBypassSelfTray{ false };
std::atomic<bool> g_runtimeHasTestOverride{ false };
FontSubstitutionSettings g_runtimeTestOverride;

// Looks up a font name (or any bilingual alias / canonical name) inside the compiled 1st-priority Custom Rule map.
const CompiledCustomMatch* LookupCustomRuleForFont(
    const std::unordered_map<std::wstring, CompiledCustomMatch>& customMap,
    const std::wstring& fontName,
    const std::wstring& canonicalName = {})
{
    if (customMap.empty()) return nullptr;
    std::vector<std::wstring> probes;
    auto addProbes = [&](const std::wstring& raw) {
        std::wstring tr = TrimFontName(raw);
        if (tr.empty()) return;
        CollectAliasesForLower(ToLowerW(tr), probes);
    };
    addProbes(fontName);
    if (!canonicalName.empty() && _wcsicmp(canonicalName.c_str(), fontName.c_str()) != 0) {
        addProbes(canonicalName);
    }
    for (const auto& p : probes) {
        auto it = customMap.find(p);
        if (it != customMap.end()) {
            return &it->second;
        }
    }
    return nullptr;
}

CompiledSlotTarget CompileTierSlotTarget(
    const std::wstring& configuredFont,
    const std::unordered_map<std::wstring, CompiledCustomMatch>& customMap)
{
    CompiledSlotTarget slot{};
    std::wstring trimmed = TrimFontName(configuredFont);
    if (trimmed.empty()) return slot;

    std::wstring canonical = ResolveCanonicalInstalledFontName(trimmed);
    if (canonical.empty() || IsFontExcludedFromSubstitution(canonical)) {
        // Uninstalled or excluded font -> inactive (falls back to system default).
        // Exception: if a 1st-priority Custom Rule explicitly maps this uninstalled font name
        // to an installed target, follow the 1st-priority Custom Rule!
        if (const CompiledCustomMatch* m = LookupCustomRuleForFont(customMap, trimmed)) {
            if (!m->target.empty()) {
                slot.configuredAndInstalled = true;
                slot.effectiveTarget = m->target;
            }
        }
        return slot;
    }

    slot.configuredAndInstalled = true;
    // 1st-priority Custom Font Group Rule ALWAYS overrides a Tier 2/3 configured target!
    if (const CompiledCustomMatch* m = LookupCustomRuleForFont(customMap, trimmed, canonical)) {
        slot.effectiveTarget = m->target; // May be redirected target OR empty (system default)
    } else {
        slot.effectiveTarget = canonical;
    }
    return slot;
}

std::shared_ptr<const CompiledRuntimeFontSub> CompileSettings(const FontSubstitutionSettings& settings) {
    auto compiled = std::make_shared<CompiledRuntimeFontSub>();
    compiled->enabled            = settings.enabled;
    compiled->winUiEnabled       = settings.enabled && settings.winUi.enabled;
    compiled->commonStyleEnabled = settings.enabled && settings.commonStyleEnabled;
    if (!settings.enabled) {
        return compiled;
    }

    // 1. Compile 1st-priority Custom Font Group Rules FIRST so Tier 2 & Tier 3 can resolve chained overrides!
    bool hasActiveCustomRule = false;
    for (size_t rIdx = 0; rIdx < settings.rules.size(); ++rIdx) {
        const auto& rule = settings.rules[rIdx];
        if (rule.sources.empty()) continue;
        // If target font is empty or NOT installed on this system, record an explicit empty
        // override for its source fonts so they ALWAYS keep their system default!
        std::wstring canonicalTarget;
        if (!rule.target.empty()) {
            canonicalTarget = ResolveCanonicalInstalledFontName(rule.target);
            if (IsFontExcludedFromSubstitution(canonicalTarget)) {
                canonicalTarget.clear();
            }
        }
        if (!canonicalTarget.empty()) {
            hasActiveCustomRule = true;
        }

        for (const auto& srcRaw : rule.sources) {
            std::wstring src = TrimFontName(srcRaw);
            if (src.empty() || IsFontExcludedFromSubstitution(src)) continue;
            std::wstring srcLow = ToLowerW(src);
            std::vector<std::wstring> aliases;
            CollectAliasesForLower(srcLow, aliases);
            for (const auto& al : aliases) {
                if (compiled->customSourceToTarget.find(al) == compiled->customSourceToTarget.end()) {
                    compiled->customSourceToTarget.emplace(al, CompiledCustomMatch{ canonicalTarget, rIdx });
                }
            }
        }
    }

    // 2. Compile 2nd-priority Windows UI System Font slots (respecting 1st-priority Custom Rules!)
    bool hasActiveWinUi = false;
    if (compiled->winUiEnabled) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            compiled->winUiSlots[i] = CompileTierSlotTarget(settings.winUi.fonts[i], compiled->customSourceToTarget);
            if (!compiled->winUiSlots[i].effectiveTarget.empty()) {
                hasActiveWinUi = true;
            }
        }

        // Populate locale-aware OS native System UI & Legacy Dialog face sets so Korean/CJK/Legacy Windows UI
        // (e.g. "맑은 고딕", "Malgun Gothic", "굴림", "MS Shell Dlg", "MS Shell Dlg 2", "Tahoma", "Yu Gothic UI")
        // resolves cleanly alongside "Segoe UI"!
        auto addFaceWithAliases = [](std::unordered_set<std::wstring>& dst, const std::wstring& face) {
            std::wstring t = TrimFontName(face);
            if (t.empty()) return;
            std::vector<std::wstring> aliases;
            CollectAliasesForLower(ToLowerW(t), aliases);
            for (const auto& al : aliases) {
                dst.insert(al);
            }
        };

        static constexpr const wchar_t* kBuiltInSystemFaces[] = {
            L"segoe ui", L"segoe ui variable", L"segoe ui variable text",
            L"segoe ui light", L"segoe ui semilight", L"segoe ui semibold",
            L"system", L"yu gothic ui", L"meiryo ui", L"ms ui gothic",
            L"microsoft yahei ui", L"microsoft jhenghei ui"
        };
        for (const wchar_t* f : kBuiltInSystemFaces) {
            addFaceWithAliases(compiled->nativeSystemFacesLower, f);
        }

        static constexpr const wchar_t* kBuiltInDialogFaces[] = {
            L"ms shell dlg", L"ms shell dlg 2", L"ms sans serif",
            L"microsoft sans serif", L"tahoma", L"helv"
        };
        for (const wchar_t* f : kBuiltInDialogFaces) {
            addFaceWithAliases(compiled->nativeDialogFacesLower, f);
        }

        std::wstring nativeFonts[kWinUiFontComponentCount];
        std::wstring origShellDlg, origShellDlg2;
        if (!NativeRegistryGuard::TryLoadBackedUpNativeWinUiFonts(nativeFonts, &origShellDlg, &origShellDlg2)) {
            QueryNativeWinUiComponentFonts(nativeFonts);
            HKEY hSub = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes", 0, KEY_READ, &hSub) == ERROR_SUCCESS) {
                auto readSub = [&](const wchar_t* vn, std::wstring& out) {
                    wchar_t buf[LF_FACESIZE * 2]{};
                    DWORD type = 0, sz = sizeof(buf);
                    if (RegQueryValueExW(hSub, vn, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS && type == REG_SZ) {
                        out = TrimFontName(buf);
                    }
                };
                readSub(L"MS Shell Dlg", origShellDlg);
                readSub(L"MS Shell Dlg 2", origShellDlg2);
                RegCloseKey(hSub);
            }
        }
        addFaceWithAliases(compiled->nativeSystemFacesLower, nativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)]);
        addFaceWithAliases(compiled->nativeSystemFacesLower, nativeFonts[static_cast<size_t>(WinUiFontComponent::Message)]);
        if (!origShellDlg.empty())  addFaceWithAliases(compiled->nativeDialogFacesLower, origShellDlg);
        if (!origShellDlg2.empty()) addFaceWithAliases(compiled->nativeDialogFacesLower, origShellDlg2);
    }

    // 3. Compile 3rd-priority Common Style slots (respecting 1st-priority Custom Rules!)
    if (compiled->commonStyleEnabled) {
        compiled->sansSlot  = CompileTierSlotTarget(settings.sansSerifFont,  compiled->customSourceToTarget);
        compiled->serifSlot = CompileTierSlotTarget(settings.serifFont,      compiled->customSourceToTarget);
        compiled->fixedSlot = CompileTierSlotTarget(settings.fixedWidthFont, compiled->customSourceToTarget);
    }

    compiled->hasAnyEffectiveWinUiOrCustom = hasActiveCustomRule || hasActiveWinUi;
    compiled->hasAnyEffectiveRule =
        compiled->hasAnyEffectiveWinUiOrCustom ||
        !compiled->sansSlot.effectiveTarget.empty() ||
        !compiled->serifSlot.effectiveTarget.empty() ||
        !compiled->fixedSlot.effectiveTarget.empty();
    return compiled;
}

std::shared_ptr<const CompiledRuntimeFontSub> GetOrReloadCompiledRuntime(LONG currentGeneration) {
    // Reentrancy guard: while compiling font substitution settings (which queries GDI/DirectWrite
    // installed font catalogs and OS WindowMetrics), any hook re-entry on this thread MUST bail out
    // immediately without re-entering CompileSettings or locking g_runtimeMutex recursively!
    if (t_runtimeCompileDepth > 0 || t_catalogBuildDepth > 0) {
        return nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire) && g_runtimeCompiled) {
            return g_runtimeCompiled;
        }
        if (g_runtimeCachedGen.load(std::memory_order_acquire) == currentGeneration && g_runtimeCompiled) {
            return g_runtimeCompiled;
        }
    }

    // Perform disk I/O + GDI/DirectWrite catalog & WindowMetrics compilation COMPLETELY OUTSIDE g_runtimeMutex!
    ScopedTlsDepth compileGuard(t_runtimeCompileDepth);
    FontSubstitutionSettings loaded;
    bool useOverride = false;
    {
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            if (g_runtimeCompiled) return g_runtimeCompiled;
            loaded = g_runtimeTestOverride;
            useOverride = true;
        } else if (g_runtimeCachedGen.load(std::memory_order_relaxed) == currentGeneration && g_runtimeCompiled) {
            return g_runtimeCompiled;
        }
    }
    if (!useOverride) {
        LoadFontSubstitutionSettings(loaded);
    }
    auto compiled = CompileSettings(loaded);

    std::lock_guard<std::mutex> lock(g_runtimeMutex);
    if (useOverride) {
        if (!g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            return g_runtimeCompiled;
        }
        g_runtimeCompiled = compiled;
        g_runtimeHasEffective.store(compiled->hasAnyEffectiveRule, std::memory_order_release);
        g_runtimeHasWinUiEffective.store(compiled->hasAnyEffectiveWinUiOrCustom, std::memory_order_release);
        return compiled;
    }
    if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
        return g_runtimeCompiled;
    }
    if (g_runtimeCachedGen.load(std::memory_order_relaxed) == currentGeneration && g_runtimeCompiled) {
        return g_runtimeCompiled;
    }
    g_runtimeCompiled = compiled;
    g_runtimeHasEffective.store(compiled->hasAnyEffectiveRule, std::memory_order_release);
    g_runtimeHasWinUiEffective.store(compiled->hasAnyEffectiveWinUiOrCustom, std::memory_order_release);
    g_runtimeCachedGen.store(currentGeneration, std::memory_order_release);
    return compiled;
}

// Classifies direct GDI/DirectWrite requests for official Microsoft Windows UI & Legacy Win32 system font faces.
bool TryResolveWinUiDirectFace(
    const CompiledRuntimeFontSub& c,
    const std::wstring& reqLow,
    const CompiledSlotTarget*& outSlot)
{
    outSlot = nullptr;
    if (!c.winUiEnabled) return false;

    auto pickFirstConfigured = [&](WinUiFontComponent primary, WinUiFontComponent fallback) -> const CompiledSlotTarget* {
        const auto& p = c.winUiSlots[static_cast<size_t>(primary)];
        if (p.configuredAndInstalled) return &p;
        const auto& f = c.winUiSlots[static_cast<size_t>(fallback)];
        if (f.configuredAndInstalled) return &f;
        return nullptr;
    };

    if (reqLow == L"segoe ui variable display") {
        outSlot = pickFirstConfigured(WinUiFontComponent::Caption, WinUiFontComponent::SystemUi);
        return outSlot != nullptr;
    }
    if (reqLow == L"segoe ui variable small") {
        outSlot = pickFirstConfigured(WinUiFontComponent::Status, WinUiFontComponent::SystemUi);
        return outSlot != nullptr;
    }
    if (c.nativeDialogFacesLower.find(reqLow) != c.nativeDialogFacesLower.end()) {
        outSlot = pickFirstConfigured(WinUiFontComponent::Message, WinUiFontComponent::SystemUi);
        return outSlot != nullptr;
    }
    if (c.nativeSystemFacesLower.find(reqLow) != c.nativeSystemFacesLower.end()) {
        const auto& s = c.winUiSlots[static_cast<size_t>(WinUiFontComponent::SystemUi)];
        if (s.configuredAndInstalled) {
            outSlot = &s;
            return true;
        }
    }
    return false;
}

bool ResolveFromCompiled(
    const CompiledRuntimeFontSub& c,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily,
    std::wstring& outTargetFont)
{
    if (!c.enabled || !c.hasAnyEffectiveRule) return false;

    std::wstring req = TrimFontName(requestedFont);
    if (req.empty() || IsFontExcludedFromSubstitution(req)) return false;

    std::wstring reqLow = ToLowerW(req);

    // 1. 1st Priority (Highest): Custom Font Group Rules (exact/alias match)
    if (!c.customSourceToTarget.empty()) {
        auto it = c.customSourceToTarget.find(reqLow);
        if (it != c.customSourceToTarget.end()) {
            // Empty target means rule had an empty or uninstalled target -> keep system default!
            if (it->second.target.empty() || AreSameFontFamilyByAlias(it->second.target, req)) {
                return false;
            }
            outTargetFont = it->second.target;
            return true;
        }
    }

    // 2. 2nd Priority (Middle): Windows UI System Font Replacement (strictly above Common Style!)
    if (c.winUiEnabled) {
        const CompiledSlotTarget* winSlot = nullptr;
        if (TryResolveWinUiDirectFace(c, reqLow, winSlot) && winSlot) {
            if (winSlot->effectiveTarget.empty() || AreSameFontFamilyByAlias(winSlot->effectiveTarget, req)) {
                return false;
            }
            outTargetFont = winSlot->effectiveTarget;
            return true;
        }
    }

    // 3. 3rd Priority (Lowest): Common Style Rules (Sans-serif / Serif / Fixed-width)
    if (c.commonStyleEnabled) {
        SaeotFontGenericStyle style = ClassifyFontGenericStyle(req, gdiPitchAndFamily);
        const CompiledSlotTarget* slot = nullptr;
        switch (style) {
            case SaeotFontGenericStyle::SansSerif:  slot = &c.sansSlot;  break;
            case SaeotFontGenericStyle::Serif:      slot = &c.serifSlot; break;
            case SaeotFontGenericStyle::FixedWidth: slot = &c.fixedSlot; break;
            default: break;
        }
        if (slot && !slot->effectiveTarget.empty()) {
            if (AreSameFontFamilyByAlias(slot->effectiveTarget, req)) {
                return false;
            }
            outTargetFont = slot->effectiveTarget;
            return true;
        }
    }

    return false;
}

bool ResolveWinUiComponentFromCompiled(
    const CompiledRuntimeFontSub& c,
    WinUiFontComponent component,
    const std::wstring& originalOsFont,
    std::wstring& outTargetFont)
{
    if (!c.enabled || !c.hasAnyEffectiveRule) return false;
    const size_t idx = static_cast<size_t>(component);
    if (idx >= kWinUiFontComponentCount) return false;

    std::wstring orig = TrimFontName(originalOsFont);

    // 1. 1st Priority (Highest): Custom Font Group Rule matching the underlying OS font directly!
    if (!orig.empty() && !IsFontExcludedFromSubstitution(orig) && !c.customSourceToTarget.empty()) {
        if (const CompiledCustomMatch* m = LookupCustomRuleForFont(c.customSourceToTarget, orig)) {
            if (m->target.empty() || AreSameFontFamilyByAlias(m->target, orig)) {
                return false;
            }
            outTargetFont = m->target;
            return true;
        }
    }

    // 2. 2nd Priority (Middle): Windows UI System Font configured for this component
    //    (effectiveTarget already reflects any 1st-priority Custom Rule override on the chosen target!)
    if (c.winUiEnabled) {
        const auto& slot = c.winUiSlots[idx];
        if (slot.configuredAndInstalled) {
            if (slot.effectiveTarget.empty() ||
                (!orig.empty() && AreSameFontFamilyByAlias(slot.effectiveTarget, orig))) {
                return false;
            }
            outTargetFont = slot.effectiveTarget;
            return true;
        }
    }

    // 3. 3rd Priority (Lowest): Common Style fallback on the OS font (only when Tier 1 & Tier 2 didn't claim it)
    if (c.commonStyleEnabled && !orig.empty() && !IsFontExcludedFromSubstitution(orig)) {
        SaeotFontGenericStyle style = ClassifyFontGenericStyle(orig, 0u);
        const CompiledSlotTarget* slot = nullptr;
        switch (style) {
            case SaeotFontGenericStyle::SansSerif:  slot = &c.sansSlot;  break;
            case SaeotFontGenericStyle::Serif:      slot = &c.serifSlot; break;
            case SaeotFontGenericStyle::FixedWidth: slot = &c.fixedSlot; break;
            default: break;
        }
        if (slot && !slot->effectiveTarget.empty()) {
            if (AreSameFontFamilyByAlias(slot->effectiveTarget, orig)) {
                return false;
            }
            outTargetFont = slot->effectiveTarget;
            return true;
        }
    }

    return false;
}

} // namespace

std::wstring TrimFontName(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

bool AreSameFontFamilyByAlias(const std::wstring& a, const std::wstring& b) {
    std::wstring ta = TrimFontName(a);
    std::wstring tb = TrimFontName(b);
    if (ta.empty() || tb.empty()) return false;
    if (_wcsicmp(ta.c_str(), tb.c_str()) == 0) return true;
    std::wstring la = ToLowerW(ta);
    std::wstring lb = ToLowerW(tb);
    std::vector<std::wstring> aliasesA;
    CollectAliasesForLower(la, aliasesA);
    for (const auto& al : aliasesA) {
        if (al == lb) return true;
    }
    return false;
}

const wchar_t* WinUiComponentToIniKey(WinUiFontComponent c) noexcept {
    switch (c) {
        case WinUiFontComponent::SystemUi:     return L"SystemUi";
        case WinUiFontComponent::Caption:      return L"Caption";
        case WinUiFontComponent::SmallCaption: return L"SmallCaption";
        case WinUiFontComponent::Menu:         return L"Menu";
        case WinUiFontComponent::Message:      return L"Message";
        case WinUiFontComponent::Status:       return L"Status";
        case WinUiFontComponent::Icon:         return L"Icon";
        default:                               return L"SystemUi";
    }
}

const wchar_t* WinUiComponentToCliKey(WinUiFontComponent c) noexcept {
    switch (c) {
        case WinUiFontComponent::SystemUi:     return L"system";
        case WinUiFontComponent::Caption:      return L"caption";
        case WinUiFontComponent::SmallCaption: return L"smcaption";
        case WinUiFontComponent::Menu:         return L"menu";
        case WinUiFontComponent::Message:      return L"message";
        case WinUiFontComponent::Status:       return L"status";
        case WinUiFontComponent::Icon:         return L"icon";
        default:                               return L"system";
    }
}

bool ParseWinUiComponentKey(const std::wstring& raw, WinUiFontComponent& outComp) noexcept {
    std::wstring k = ToLowerW(TrimFontName(raw));
    if (k == L"systemui" || k == L"system-ui" || k == L"system" || k == L"ui" || k == L"default") {
        outComp = WinUiFontComponent::SystemUi;
        return true;
    }
    if (k == L"caption" || k == L"titlebar" || k == L"title") {
        outComp = WinUiFontComponent::Caption;
        return true;
    }
    if (k == L"smallcaption" || k == L"small-caption" || k == L"smcaption" || k == L"tool" || k == L"toolwindow") {
        outComp = WinUiFontComponent::SmallCaption;
        return true;
    }
    if (k == L"menu" || k == L"menubar" || k == L"contextmenu") {
        outComp = WinUiFontComponent::Menu;
        return true;
    }
    if (k == L"message" || k == L"msgbox" || k == L"messagebox" || k == L"dialog") {
        outComp = WinUiFontComponent::Message;
        return true;
    }
    if (k == L"status" || k == L"statusbar" || k == L"tooltip") {
        outComp = WinUiFontComponent::Status;
        return true;
    }
    if (k == L"icon" || k == L"icontitle" || k == L"desktop" || k == L"explorer") {
        outComp = WinUiFontComponent::Icon;
        return true;
    }
    return false;
}

void QueryNativeWinUiComponentFonts(std::wstring outNativeFonts[kWinUiFontComponentCount]) {
    // Prefer the backed-up true pre-saeot OS native WindowMetrics font names whenever available so
    // OS-level SPI_SETNONCLIENTMETRICS / SPI_SETICONTITLELOGFONT updates never obscure native faces!
    if (NativeRegistryGuard::TryLoadBackedUpNativeWinUiFonts(outNativeFonts)) {
        return;
    }

    outNativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)]     = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Caption)]      = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::SmallCaption)] = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Menu)]         = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)]      = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Status)]       = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Icon)]         = L"Segoe UI";

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        auto readFace = [](const LOGFONTW& lf, std::wstring& dst) {
            std::wstring f = TrimFontName(std::wstring(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE)));
            if (!f.empty()) dst = std::move(f);
        };
        readFace(ncm.lfCaptionFont,   outNativeFonts[static_cast<size_t>(WinUiFontComponent::Caption)]);
        readFace(ncm.lfSmCaptionFont, outNativeFonts[static_cast<size_t>(WinUiFontComponent::SmallCaption)]);
        readFace(ncm.lfMenuFont,      outNativeFonts[static_cast<size_t>(WinUiFontComponent::Menu)]);
        readFace(ncm.lfMessageFont,   outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)]);
        readFace(ncm.lfStatusFont,    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Status)]);
        // On non-English Windows (e.g. Korean "맑은 고딕", Japanese "Yu Gothic UI"), MessageFont is the authentic System UI face.
        if (!outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)].empty()) {
            outNativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)] =
                outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)];
        }
    }
    LOGFONTW iconLf{};
    if (SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(iconLf), &iconLf, 0)) {
        std::wstring f = TrimFontName(std::wstring(iconLf.lfFaceName, wcsnlen(iconLf.lfFaceName, LF_FACESIZE)));
        if (!f.empty()) outNativeFonts[static_cast<size_t>(WinUiFontComponent::Icon)] = std::move(f);
    }
}

std::wstring GetFontSubConfigPath() {
    const std::wstring progPath = GetSaeotDataDir() + L"\\font_sub.ini";
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\font_sub.ini";

    ULONGLONG progFt = 0, userFt = 0;
    const bool hasProg = GetFileLastWriteTime(progPath, progFt);
    const bool hasUser = GetFileLastWriteTime(userPath, userFt);

    if (hasProg && hasUser) {
        return (userFt >= progFt) ? userPath : progPath;
    }
    if (hasUser) return userPath;
    if (hasProg) return progPath;
    return progPath;
}

bool LoadFontSubstitutionSettings(
    FontSubstitutionSettings& outSettings,
    const std::wstring* explicitPath)
{
    outSettings = FontSubstitutionSettings{};

    std::vector<std::wstring> candidates;
    if (explicitPath && !explicitPath->empty()) {
        candidates.push_back(*explicitPath);
    } else {
        const std::wstring progPath = GetSaeotDataDir() + L"\\font_sub.ini";
        const std::wstring userPath = GetSaeotUserDataDir() + L"\\font_sub.ini";
        ULONGLONG progFt = 0, userFt = 0;
        const bool hasProg = GetFileLastWriteTime(progPath, progFt);
        const bool hasUser = GetFileLastWriteTime(userPath, userFt);
        if (hasUser && hasProg) {
            if (userFt >= progFt) {
                candidates.push_back(userPath);
                candidates.push_back(progPath);
            } else {
                candidates.push_back(progPath);
                candidates.push_back(userPath);
            }
        } else if (hasUser) {
            candidates.push_back(userPath);
        } else if (hasProg) {
            candidates.push_back(progPath);
        }
    }

    for (const auto& path : candidates) {
        std::string raw;
        if (ReadUtf8FileAll(path, raw)) {
            return ParseFontSubSettingsUtf8(raw, outSettings);
        }
    }
    return false;
}

bool SaveFontSubstitutionSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring* explicitPath)
{
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::string data = SerializeFontSubSettingsUtf8(settings);

    if (explicitPath && !explicitPath->empty()) {
        return WriteUtf8FileAtomic(*explicitPath, data);
    }

    EnsureSaeotDataDirectoryAcls();
    const std::wstring progPath = GetSaeotDataDir() + L"\\font_sub.ini";
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\font_sub.ini";

    bool okProg = WriteUtf8FileAtomic(progPath, data);
    bool okUser = (_wcsicmp(progPath.c_str(), userPath.c_str()) != 0)
        ? WriteUtf8FileAtomic(userPath, data)
        : okProg;

    InvalidateRuntimeFontSubstitutionCache();
    return okProg || okUser;
}

std::vector<std::wstring> EnumerateInstalledSystemFonts(bool forceRefresh) {
    EnsureCatalogLoaded(forceRefresh);
    std::lock_guard<std::mutex> lock(g_catalogMutex);
    return g_catalog.displayNames;
}

std::vector<std::wstring> SearchInstalledSystemFonts(const std::wstring& query, size_t maxResults) {
    std::vector<std::wstring> names = EnumerateInstalledSystemFonts(false);
    std::wstring q = ToLowerW(TrimFontName(query));
    if (q.empty()) {
        if (maxResults > 0 && names.size() > maxResults) names.resize(maxResults);
        return names;
    }

    std::vector<std::wstring> exact;
    std::vector<std::wstring> prefix;
    std::vector<std::wstring> contains;

    for (const auto& nm : names) {
        std::wstring low = ToLowerW(nm);
        if (low == q) {
            exact.push_back(nm);
        } else if (low.rfind(q, 0) == 0) {
            prefix.push_back(nm);
        } else if (low.find(q) != std::wstring::npos) {
            contains.push_back(nm);
        }
    }

    std::vector<std::wstring> out;
    const size_t total = exact.size() + prefix.size() + contains.size();
    const size_t limit = (maxResults > 0) ? std::min(maxResults, total) : total;
    out.reserve(limit);
    auto appendUpTo = [&](const std::vector<std::wstring>& src) {
        for (const auto& s : src) {
            if (out.size() >= limit) return;
            out.push_back(s);
        }
    };
    appendUpTo(exact);
    appendUpTo(prefix);
    appendUpTo(contains);
    return out;
}

std::wstring ResolveCanonicalInstalledFontName(const std::wstring& fontName) {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsInternalOrHiddenFontName(trimmed)) return {};

    std::wstring low = ToLowerW(trimmed);
    EnsureCatalogLoaded(false);
    std::lock_guard<std::mutex> lock(g_catalogMutex);
    auto it = g_catalog.lowerToCanonical.find(low);
    if (it != g_catalog.lowerToCanonical.end()) {
        return it->second;
    }
    return {};
}

bool IsFontInstalledOnSystem(const std::wstring& fontName) {
    return !ResolveCanonicalInstalledFontName(fontName).empty();
}

void InvalidateInstalledFontCatalog() {
    std::lock_guard<std::mutex> lock(g_catalogMutex);
    g_catalog.loaded = false;
}

bool IsFontExcludedFromSubstitution(const std::wstring& fontName) noexcept {
    try {
    if (fontName.empty() || fontName[0] == L'@') return true;
    std::wstring low = ToLowerW(fontName);
    static constexpr const wchar_t* kExcludedExact[] = {
        L"symbol", L"marlett", L"webdings", L"wingdings", L"wingdings 2", L"wingdings 3",
        L"saeot symbols", L"segoe ui symbol", L"segoe ui emoji", L"segoe fluent icons",
        L"segoe mdl2 assets", L"hololens mdl2 assets", L"segoe boot semilight",
        L"apple color emoji", L"noto color emoji", L"twemoji", L"cambria math",
        L"ms outlook", L"mt extra", L"bookshelf symbol 7", L"ms reference specialty"
    };
    for (const wchar_t* ex : kExcludedExact) {
        if (low == ex) return true;
    }

    static constexpr const wchar_t* kExcludedSub[] = {
        L"emoji", L"icon", L"mdl2", L"fontawesome", L"font awesome",
        L"codicon", L"icomoon", L"dingbat", L"wingding", L"webding",
        L"barcode", L"marlett", L"material symbols", L"saeot symbols",
        L"(saeot)", L"segoe boot", L"glyph", L"symbol"
    };
    for (const wchar_t* sub : kExcludedSub) {
        if (low.find(sub) != std::wstring::npos) return true;
    }
    return false;
    } catch (...) {
        return true;
    }
}

SaeotFontGenericStyle ClassifyFontGenericStyle(const std::wstring& fontName, uint8_t gdiPitchAndFamily) noexcept {
    try {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsFontExcludedFromSubstitution(trimmed)) {
        return SaeotFontGenericStyle::None;
    }

    std::wstring low = ToLowerW(trimmed);

    // 1. Exact & well-known Fixed-width / Monospace families
    static constexpr const wchar_t* kFixedExact[] = {
        L"monospace", L"fixed", L"courier", L"courier new",
        L"consolas", L"cascadia mono", L"cascadia code", L"lucida console",
        L"jetbrains mono", L"fira code", L"fira mono", L"source code pro", L"hack",
        L"inconsolata", L"ubuntu mono", L"roboto mono", L"sf mono", L"menlo", L"monaco",
        L"dejavu sans mono", L"liberation mono", L"noto sans mono", L"d2coding",
        L"nanumgothiccoding", L"나눔고딕코딩", L"gulimche", L"굴림체", L"dotumche", L"돋움체",
        L"batangche", L"바탕체", L"gungsuhche", L"궁서체", L"ms gothic", L"ｍｓ ゴシック",
        L"nsimsun", L"新宋体", L"mingliu", L"細明體", L"biz udgothic", L"sarasa mono",
        L"iosevka", L"ibm plex mono", L"meslo", L"droid sans mono", L"victor mono",
        L"maple mono", L"geist mono", L"anonymous pro", L"ocr a extended"
    };
    for (const wchar_t* f : kFixedExact) {
        if (low == f) return SaeotFontGenericStyle::FixedWidth;
    }
    static constexpr const wchar_t* kFixedSub[] = {
        L"mono", L"code", L"console", L"courier", L"fixed",
        L"typewriter", L"coding", L"고딕코딩", L"d2coding"
    };
    for (const wchar_t* sub : kFixedSub) {
        if (low.find(sub) != std::wstring::npos) return SaeotFontGenericStyle::FixedWidth;
    }

    // 2. Exact & well-known Serif families
    static constexpr const wchar_t* kSerifExact[] = {
        L"serif", L"times", L"times new roman", L"roman", L"georgia", L"cambria",
        L"palatino", L"palatino linotype", L"book antiqua", L"bookman old style",
        L"garamond", L"baskerville", L"constantia", L"sylfaen",
        L"sitka", L"sitka text", L"sitka display", L"sitka heading", L"sitka subheading",
        L"sitka small", L"sitka banner",
        L"batang", L"바탕", L"gungsuh", L"궁서", L"명조",
        L"nanummyeongjo", L"나눔명조", L"kopubbatang", L"kopubworldbatang",
        L"noto serif", L"noto serif kr", L"noto serif jp", L"noto serif sc", L"noto serif tc",
        L"source serif", L"source serif 4", L"ibm plex serif", L"merriweather",
        L"playfair display", L"lora", L"pt serif", L"liberation serif", L"dejavu serif",
        L"simsun", L"宋体", L"pmingliu", L"新細明體", L"ms mincho", L"ms pmincho",
        L"ｍｓ 明朝", L"ｍｓ ｐ明朝", L"yu mincho", L"游明朝", L"biz udmincho", L"biz udpmincho",
        L"hiragino mincho", L"applemyungjo", L"애플명조", L"ridibatang", L"리디바탕",
        L"gowun batang", L"고운바탕", L"maruburi", L"마루부리"
    };
    for (const wchar_t* f : kSerifExact) {
        if (low == f) return SaeotFontGenericStyle::Serif;
    }
    if (low.find(L"sans") == std::wstring::npos) {
        static constexpr const wchar_t* kSerifSub[] = {
            L"serif", L"mincho", L"myeongjo", L"myungjo", L"명조", L"바탕", L"궁서",
            L"batang", L"gungsuh", L"simsun", L"mingliu", L"garamond", L"palatino",
            L"baskerville", L"georgia", L"cambria", L"times", L"sitka"
        };
        for (const wchar_t* sub : kSerifSub) {
            if (low.find(sub) != std::wstring::npos) return SaeotFontGenericStyle::Serif;
        }
    }

    // 3. Exact & well-known Sans-serif families
    static constexpr const wchar_t* kSansExact[] = {
        L"sans-serif", L"sans", L"system-ui", L"-apple-system", L"ui-sans-serif",
        L"ms shell dlg", L"ms shell dlg 2", L"ms sans serif", L"microsoft sans serif",
        L"segoe ui", L"segoe ui variable", L"segoe ui variable text",
        L"segoe ui variable display", L"segoe ui variable small",
        L"malgun gothic", L"맑은 고딕", L"arial", L"helvetica", L"helvetica neue",
        L"verdana", L"tahoma", L"calibri", L"aptos", L"candara", L"corbel",
        L"trebuchet ms", L"franklin gothic", L"impact", L"gulim", L"굴림",
        L"dotum", L"돋움", L"고딕", L"nanumgothic", L"나눔고딕",
        L"nanumbarungothic", L"나눔바른고딕", L"nanumsquare", L"나눔스퀘어",
        L"pretendard", L"프리텐다드", L"suit", L"wanted sans",
        L"noto sans", L"noto sans kr", L"noto sans cjk kr", L"noto sans jp",
        L"noto sans sc", L"noto sans tc", L"inter", L"roboto", L"open sans",
        L"lato", L"montserrat", L"source sans", L"source sans 3", L"ibm plex sans",
        L"sf pro", L"sf pro text", L"sf pro display", L"apple sd gothic neo",
        L"yu gothic", L"yu gothic ui", L"游ゴシック", L"meiryo", L"meiryo ui", L"メイリオ",
        L"ms pgothic", L"ms ui gothic", L"ｍｓ ｐゴシック",
        L"microsoft yahei", L"microsoft yahei ui", L"微软雅黑",
        L"microsoft jhenghei", L"microsoft jhenghei ui", L"微軟正黑體",
        L"simhei", L"黑体", L"dejavu sans", L"liberation sans", L"ubuntu", L"cantarell",
        L"nirmala ui", L"leelawadee ui", L"gadugi", L"ebrima", L"bahnschrift", L"jetendard"
    };
    for (const wchar_t* f : kSansExact) {
        if (low == f) return SaeotFontGenericStyle::SansSerif;
    }
    static constexpr const wchar_t* kSansSub[] = {
        L"sans", L"gothic", L"고딕", L"굴림", L"돋움", L"gulim", L"dotum",
        L"yahei", L"jhenghei", L"meiryo", L"pretendard", L"inter", L"roboto",
        L"arial", L"helvetica", L"segoe ui", L"tahoma", L"verdana", L"calibri", L"aptos"
    };
    for (const wchar_t* sub : kSansSub) {
        if (low.find(sub) != std::wstring::npos) return SaeotFontGenericStyle::SansSerif;
    }

    // 4. Fallback to GDI lfPitchAndFamily (passed directly or looked up from installed catalog!)
    uint8_t pf = gdiPitchAndFamily;
    if (pf == 0 && t_catalogBuildDepth == 0) {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) {
            auto it = g_catalog.lowerToPitchFam.find(low);
            if (it != g_catalog.lowerToPitchFam.end()) {
                pf = it->second;
            }
        }
    }
    if (pf != 0) {
        const uint8_t pitch = pf & 0x03u;
        const uint8_t fam   = pf & 0xF0u;
        if (pitch == FIXED_PITCH || fam == FF_MODERN) return SaeotFontGenericStyle::FixedWidth;
        if (fam == FF_ROMAN) return SaeotFontGenericStyle::Serif;
        if (fam == FF_SWISS) return SaeotFontGenericStyle::SansSerif;
    }

    return SaeotFontGenericStyle::None;
    } catch (...) {
        return SaeotFontGenericStyle::None;
    }
}

bool ResolveFontSubstitutionFromSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily,
    std::wstring& outTargetFont)
{
    auto compiled = CompileSettings(settings);
    return ResolveFromCompiled(*compiled, requestedFont, gdiPitchAndFamily, outTargetFont);
}

bool ResolveWinUiComponentFontFromSettings(
    const FontSubstitutionSettings& settings,
    WinUiFontComponent component,
    const std::wstring& originalOsFont,
    std::wstring& outTargetFont)
{
    auto compiled = CompileSettings(settings);
    return ResolveWinUiComponentFromCompiled(*compiled, component, originalOsFont, outTargetFont);
}

FontSubPriorityReport AnalyzeFontSubstitutionPriorities(
    const FontSubstitutionSettings& settings,
    const std::wstring* nativeFontsOverride)
{
    FontSubPriorityReport report{};

    std::wstring nativeFonts[kWinUiFontComponentCount];
    if (nativeFontsOverride) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            nativeFonts[i] = TrimFontName(nativeFontsOverride[i]);
            if (nativeFonts[i].empty()) nativeFonts[i] = L"Segoe UI";
        }
    } else {
        QueryNativeWinUiComponentFonts(nativeFonts);
    }

    // Build custom-rule lookup regardless of master enabled toggle so the Settings UI
    // shows exact priority conflict/adjustment explanations live while editing!
    FontSubstitutionSettings analysisCopy = settings;
    analysisCopy.enabled = true;
    auto compiled = CompileSettings(analysisCopy);

    // 1. Analyze all 7 Windows UI System Font components (2nd priority vs 1st-priority Custom Rules)
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto comp = static_cast<WinUiFontComponent>(i);
        auto& res = report.winUi[i];
        res.component = comp;
        res.configuredFont = TrimFontName(settings.winUi.fonts[i]);

        const std::wstring canonicalCfg = res.configuredFont.empty()
            ? std::wstring{}
            : ResolveCanonicalInstalledFontName(res.configuredFont);
        res.isUninstalled = !res.configuredFont.empty() && canonicalCfg.empty();

        // Check 1A: Does a 1st-priority Custom Rule override the component's underlying OS font directly?
        std::vector<std::wstring> osProbes;
        osProbes.push_back(nativeFonts[i]);
        if (comp == WinUiFontComponent::SystemUi) {
            osProbes.push_back(L"Segoe UI");
            osProbes.push_back(L"Segoe UI Variable");
            osProbes.push_back(L"Segoe UI Variable Text");
        } else if (comp == WinUiFontComponent::Message) {
            osProbes.push_back(L"MS Shell Dlg");
            osProbes.push_back(L"MS Shell Dlg 2");
        }

        const CompiledCustomMatch* directOsMatch = nullptr;
        std::wstring matchedOsFont;
        for (const auto& probe : osProbes) {
            if (const CompiledCustomMatch* m = LookupCustomRuleForFont(compiled->customSourceToTarget, probe)) {
                directOsMatch = m;
                matchedOsFont = probe;
                break;
            }
        }

        // Check 1B: Does a 1st-priority Custom Rule redirect/clear the configured target font itself?
        const CompiledCustomMatch* targetMatch = nullptr;
        if (!res.configuredFont.empty()) {
            targetMatch = LookupCustomRuleForFont(compiled->customSourceToTarget, res.configuredFont, canonicalCfg);
        }

        if (directOsMatch) {
            res.effectiveFont = directOsMatch->target;
            // Emit priority-adjustment reason when the user configured a font for this component
            // that is superseded by a 1st-priority Custom Rule directly matching the OS font.
            if (!res.configuredFont.empty()) {
                FontPriorityAdjustment adj{};
                adj.kind              = PriorityAdjustmentKind::SystemSourceOverriddenByCustom;
                adj.ruleIndex         = directOsMatch->ruleIndex;
                adj.configuredFont    = res.configuredFont;
                adj.effectiveFont     = directOsMatch->target;
                adj.conflictingSource = matchedOsFont;
                adj.ruleTargetFont    = directOsMatch->target;
                res.adjustments.push_back(std::move(adj));
            }
        } else if (!res.configuredFont.empty()) {
            if (targetMatch) {
                res.effectiveFont = targetMatch->target;
                FontPriorityAdjustment adj{};
                adj.kind = targetMatch->target.empty()
                    ? PriorityAdjustmentKind::TargetClearedByCustomRule
                    : PriorityAdjustmentKind::TargetRedirectedByCustomRule;
                adj.ruleIndex         = targetMatch->ruleIndex;
                adj.configuredFont    = res.configuredFont;
                adj.effectiveFont     = targetMatch->target;
                adj.conflictingSource = res.configuredFont;
                adj.ruleTargetFont    = targetMatch->target;
                res.adjustments.push_back(std::move(adj));
            } else if (!res.isUninstalled && !IsFontExcludedFromSubstitution(canonicalCfg)) {
                res.effectiveFont = canonicalCfg;
            }
        }
    }

    // 2. Analyze all 3 Common Styles (3rd priority vs 1st-priority Custom Rules & 2nd-priority Windows UI)
    const SaeotFontGenericStyle styles[3] = {
        SaeotFontGenericStyle::SansSerif,
        SaeotFontGenericStyle::Serif,
        SaeotFontGenericStyle::FixedWidth
    };
    const std::wstring* commonSlots[3] = {
        &settings.sansSerifFont,
        &settings.serifFont,
        &settings.fixedWidthFont
    };

    for (size_t s = 0; s < 3; ++s) {
        auto& res = report.common[s];
        res.style          = styles[s];
        res.configuredFont = TrimFontName(*commonSlots[s]);

        const std::wstring canonicalCfg = res.configuredFont.empty()
            ? std::wstring{}
            : ResolveCanonicalInstalledFontName(res.configuredFont);
        res.isUninstalled = !res.configuredFont.empty() && canonicalCfg.empty();

        // 2A: Configured Common Style representative font is itself redirected/cleared by a 1st-priority Custom Rule!
        if (!res.configuredFont.empty()) {
            if (const CompiledCustomMatch* m = LookupCustomRuleForFont(compiled->customSourceToTarget, res.configuredFont, canonicalCfg)) {
                res.effectiveFont = m->target;
                FontPriorityAdjustment adj{};
                adj.kind = m->target.empty()
                    ? PriorityAdjustmentKind::TargetClearedByCustomRule
                    : PriorityAdjustmentKind::TargetRedirectedByCustomRule;
                adj.ruleIndex         = m->ruleIndex;
                adj.configuredFont    = res.configuredFont;
                adj.effectiveFont     = m->target;
                adj.conflictingSource = res.configuredFont;
                adj.ruleTargetFont    = m->target;
                res.adjustments.push_back(std::move(adj));
            } else if (!res.isUninstalled && !IsFontExcludedFromSubstitution(canonicalCfg)) {
                res.effectiveFont = canonicalCfg;
            }
        }

        // Only report partial/tier overrides when this Common Style slot actually has a configured font
        if (!res.configuredFont.empty()) {
            // 2B: Individual source fonts of this generic style claimed by 1st-priority Custom Rules
            for (size_t rIdx = 0; rIdx < settings.rules.size(); ++rIdx) {
                const auto& rule = settings.rules[rIdx];
                if (rule.sources.empty()) continue;
                std::wstring matchedSrcs;
                for (const auto& srcRaw : rule.sources) {
                    std::wstring src = TrimFontName(srcRaw);
                    if (src.empty()) continue;
                    // Skip if this is already covered by 2A (same font as configuredFont)
                    if (_wcsicmp(src.c_str(), res.configuredFont.c_str()) == 0) continue;
                    if (ClassifyFontGenericStyle(src, 0u) == styles[s]) {
                        if (!matchedSrcs.empty()) matchedSrcs += L", ";
                        matchedSrcs += src;
                    }
                }
                if (!matchedSrcs.empty()) {
                    std::wstring effRuleTgt = rule.target.empty()
                        ? std::wstring{}
                        : ResolveCanonicalInstalledFontName(rule.target);
                    FontPriorityAdjustment adj{};
                    adj.kind              = PriorityAdjustmentKind::StylePartiallyOverriddenByCustom;
                    adj.ruleIndex         = rIdx;
                    adj.configuredFont    = res.configuredFont;
                    adj.effectiveFont     = res.effectiveFont;
                    adj.conflictingSource = matchedSrcs;
                    adj.ruleTargetFont    = effRuleTgt;
                    res.adjustments.push_back(std::move(adj));
                }
            }

            // 2C: 2nd-priority Windows UI System Font(s) overriding this 3rd-priority Common Style
            if (settings.winUi.enabled) {
                std::wstring winUiList;
                for (size_t wi = 0; wi < kWinUiFontComponentCount; ++wi) {
                    const auto& wRes = report.winUi[wi];
                    if (wRes.configuredFont.empty() || wRes.effectiveFont.empty()) continue;
                    if (ClassifyFontGenericStyle(nativeFonts[wi], 0u) == styles[s]) {
                        if (!winUiList.empty()) winUiList += L", ";
                        winUiList += std::wstring(WinUiComponentToIniKey(static_cast<WinUiFontComponent>(wi))) +
                                     L":" + wRes.effectiveFont;
                    }
                }
                if (!winUiList.empty()) {
                    FontPriorityAdjustment adj{};
                    adj.kind              = PriorityAdjustmentKind::StyleOverriddenByWinUi;
                    adj.configuredFont    = res.configuredFont;
                    adj.effectiveFont     = res.effectiveFont;
                    adj.conflictingSource = winUiList;
                    res.adjustments.push_back(std::move(adj));
                }
            }
        }
    }

    return report;
}

bool IsFontSubstitutionBypassedForCurrentProcess() noexcept {
    try {
        if (g_runtimeBypassOverride.load(std::memory_order_acquire)) return true;
        if (!g_runtimeBypassInit.load(std::memory_order_acquire)) {
            std::wstring proc = GetCurrentProcessNameLower();
            bool isTray = (proc == L"saeot_tray.exe");
            g_runtimeBypassSelfTray.store(isTray, std::memory_order_release);
            g_runtimeBypassInit.store(true, std::memory_order_release);
        }
        return g_runtimeBypassSelfTray.load(std::memory_order_acquire);
    } catch (...) {
        return false;
    }
}

void SetRuntimeFontSubstitutionBypass(bool bypass) noexcept {
    g_runtimeBypassOverride.store(bypass, std::memory_order_release);
}

void SetRuntimeFontSubstitutionOverride(const FontSubstitutionSettings* settings) {
    if (settings) {
        std::shared_ptr<const CompiledRuntimeFontSub> compiled;
        {
            ScopedTlsDepth compileGuard(t_runtimeCompileDepth);
            compiled = CompileSettings(*settings);
        }
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        g_runtimeTestOverride = *settings;
        g_runtimeHasTestOverride.store(true, std::memory_order_release);
        g_runtimeCompiled = std::move(compiled);
        g_runtimeHasEffective.store(g_runtimeCompiled->hasAnyEffectiveRule, std::memory_order_release);
        g_runtimeHasWinUiEffective.store(g_runtimeCompiled->hasAnyEffectiveWinUiOrCustom, std::memory_order_release);
    } else {
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        g_runtimeHasTestOverride.store(false, std::memory_order_release);
        g_runtimeCompiled.reset();
        g_runtimeCachedGen.store(-999999, std::memory_order_release);
        g_runtimeHasEffective.store(false, std::memory_order_release);
        g_runtimeHasWinUiEffective.store(false, std::memory_order_release);
    }
}

void InvalidateRuntimeFontSubstitutionCache() noexcept {
    try {
        if (t_runtimeCompileDepth > 0) return;
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        if (!g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            g_runtimeCompiled.reset();
            g_runtimeCachedGen.store(-999999, std::memory_order_release);
        }
    } catch (...) {}
}

bool HasActiveRuntimeFontSubstitution(LONG currentGeneration) noexcept {
    try {
        if (t_runtimeCompileDepth > 0 || t_catalogBuildDepth > 0) return false;
        if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        if (g_runtimeCachedGen.load(std::memory_order_acquire) == currentGeneration) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        return compiled && compiled->hasAnyEffectiveRule;
    } catch (...) {
        return false;
    }
}

bool HasActiveRuntimeWinUiFontSubstitution(LONG currentGeneration) noexcept {
    try {
        if (t_runtimeCompileDepth > 0 || t_catalogBuildDepth > 0) return false;
        if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        if (g_runtimeCachedGen.load(std::memory_order_acquire) == currentGeneration) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        return compiled && compiled->hasAnyEffectiveRule;
    } catch (...) {
        return false;
    }
}

bool ResolveRuntimeFontSubstitution(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    std::wstring& outTargetFont)
{
    if (!requestedFont || requestedFont[0] == L'\0') return false;
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    return ResolveFromCompiled(*compiled, std::wstring(requestedFont), gdiPitchAndFamily, outTargetFont);
}

bool ResolveRuntimeWinUiComponentFont(
    WinUiFontComponent component,
    const wchar_t* originalOsFont,
    LONG currentGeneration,
    std::wstring& outTargetFont)
{
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeWinUiFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    std::wstring orig = originalOsFont ? std::wstring(originalOsFont) : std::wstring{};
    return ResolveWinUiComponentFromCompiled(*compiled, component, orig, outTargetFont);
}

} // namespace saeot
