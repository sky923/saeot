#include "saeot_safety.h"
#include "saeot_config.h"
#include "saeot_font_sub.h"
#include "saeot_symbols_font.h"
#include <aclapi.h>
#include <sddl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cwctype>
#include <map>
#include <set>
#include <vector>

namespace saeot {

HANDLE CreateMediumIlMutex(const wchar_t* name, BOOL initialOwner, bool* outAlreadyExisted) {
    if (outAlreadyExisted) *outAlreadyExisted = false;
    if (!name || !name[0]) return nullptr;

    // Grant SYSTEM/Admins full access and Authenticated Users MUTEX_ALL_ACCESS (0x001F0001) at Medium IL
    // so elevated saeot_svc/saeot_setup and standard-user saeot_tray/saeot_cli synchronize seamlessly.
    static constexpr const wchar_t* kSddls[] = {
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x001F0001;;;AU)S:(ML;;NW;;;ME)",
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x001F0001;;;AU)"
    };
    for (const wchar_t* sddl : kSddls) {
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr) && sd) {
            SECURITY_ATTRIBUTES sa{};
            sa.nLength              = sizeof(sa);
            sa.lpSecurityDescriptor = sd;
            sa.bInheritHandle       = FALSE;
            SetLastError(ERROR_SUCCESS);
            HANDLE h = CreateMutexW(&sa, initialOwner, name);
            DWORD err = GetLastError();
            LocalFree(sd);
            if (h) {
                if (outAlreadyExisted) *outAlreadyExisted = (err == ERROR_ALREADY_EXISTS);
                return h;
            }
            if (err == ERROR_ACCESS_DENIED) {
                HANDLE hOpen = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, name);
                if (hOpen) {
                    if (outAlreadyExisted) *outAlreadyExisted = true;
                    return hOpen;
                }
            }
        }
    }

    SetLastError(ERROR_SUCCESS);
    HANDLE h = CreateMutexW(nullptr, initialOwner, name);
    DWORD err = GetLastError();
    if (h) {
        if (outAlreadyExisted) *outAlreadyExisted = (err == ERROR_ALREADY_EXISTS);
        return h;
    }
    if (err == ERROR_ACCESS_DENIED) {
        HANDLE hOpen = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, name);
        if (hOpen) {
            if (outAlreadyExisted) *outAlreadyExisted = true;
            return hOpen;
        }
    }
    return nullptr;
}

HANDLE CreateMediumIlEvent(const wchar_t* name, BOOL manualReset, BOOL initialState) {
    if (!name || !name[0]) return nullptr;
    // Grant SYSTEM/Admins full access and Authenticated Users EVENT_ALL_ACCESS (0x001F0003) at Medium IL
    static constexpr const wchar_t* kSddls[] = {
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x001F0003;;;AU)S:(ML;;NW;;;ME)",
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x001F0003;;;AU)"
    };
    for (const wchar_t* sddl : kSddls) {
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr) && sd) {
            SECURITY_ATTRIBUTES sa{};
            sa.nLength              = sizeof(sa);
            sa.lpSecurityDescriptor = sd;
            sa.bInheritHandle       = FALSE;
            SetLastError(ERROR_SUCCESS);
            HANDLE h = CreateEventW(&sa, manualReset, initialState, name);
            DWORD err = GetLastError();
            LocalFree(sd);
            if (h) return h;
            if (err == ERROR_ACCESS_DENIED) {
                HANDLE hOpen = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, name);
                if (hOpen) return hOpen;
            }
        }
    }
    HANDLE h = CreateEventW(nullptr, manualReset, initialState, name);
    if (h) return h;
    return OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, name);
}

void SignalConfigSyncEvent() noexcept {
    HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, kEventConfigSyncName);
    if (h) {
        SetEvent(h);
        CloseHandle(h);
    }
}

uint64_t GetCurrentOsBootId() noexcept {
    // ntdll!NtQuerySystemInformation(SystemTimeOfDayInformation=3) returns exact 64-bit BootTime
    // (100ns ticks, constant for the entire OS boot session and guaranteed to change on reboot).
    using FnNtQuerySystemInformation = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
    struct SaeotTimeOfDayInfo {
        LARGE_INTEGER BootTime;
        LARGE_INTEGER CurrentTime;
        LARGE_INTEGER TimeZoneBias;
        ULONG         TimeZoneId;
        ULONG         Reserved;
        ULONGLONG     BootTimeBias;
        ULONGLONG     SleepTimeBias;
    };
    if (HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll")) {
        auto pQuery = reinterpret_cast<FnNtQuerySystemInformation>(GetProcAddress(hNtdll, "NtQuerySystemInformation"));
        if (pQuery) {
            SaeotTimeOfDayInfo info{};
            ULONG retLen = 0;
            if (pQuery(3u /*SystemTimeOfDayInformation*/, &info, sizeof(info), &retLen) == 0 &&
                info.BootTime.QuadPart > 0) {
                return static_cast<uint64_t>(info.BootTime.QuadPart);
            }
        }
    }
    // Fallback: approximate boot minute from wall-clock minus uptime
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli{};
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    const uint64_t up100ns = GetTickCount64() * 10000ULL;
    const uint64_t boot100ns = (uli.QuadPart > up100ns) ? (uli.QuadPart - up100ns) : 1ULL;
    return boot100ns / 600000000ULL;
}

bool IsNamedMutexPresent(const wchar_t* name) {
    if (!name || !name[0]) return false;
    SetLastError(ERROR_SUCCESS);
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (h) {
        CloseHandle(h);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;
}

bool IsNamedMutexLockedByOther(const wchar_t* name) {
    if (!name || !name[0]) return false;
    SetLastError(ERROR_SUCCESS);
    HANDLE h = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, name);
    if (!h) {
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD w = WaitForSingleObject(h, 0);
    bool lockedByOther = false;
    if (w == WAIT_OBJECT_0 || w == WAIT_ABANDONED) {
        ReleaseMutex(h);
    } else if (w == WAIT_TIMEOUT) {
        lockedByOther = true;
    }
    CloseHandle(h);
    return lockedByOther;
}

bool IsSaeotUpgradeOrSetupActive() {
    return IsNamedMutexPresent(kMutexSetupInstanceName) ||
           IsNamedMutexLockedByOther(kMutexUpgradeOpName);
}

bool IsSaeotToggleOpActive() {
    return IsNamedMutexLockedByOther(kMutexToggleOpName);
}

ScopedNamedMutex::ScopedNamedMutex(const wchar_t* name, DWORD timeoutMs) {
    Acquire(name, timeoutMs);
}

ScopedNamedMutex::~ScopedNamedMutex() {
    Unlock();
}

ScopedNamedMutex::ScopedNamedMutex(ScopedNamedMutex&& other) noexcept
    : m_handle(other.m_handle), m_locked(other.m_locked)
{
    other.m_handle = nullptr;
    other.m_locked = false;
}

ScopedNamedMutex& ScopedNamedMutex::operator=(ScopedNamedMutex&& other) noexcept {
    if (this != &other) {
        Unlock();
        m_handle = other.m_handle;
        m_locked = other.m_locked;
        other.m_handle = nullptr;
        other.m_locked = false;
    }
    return *this;
}

bool ScopedNamedMutex::Acquire(const wchar_t* name, DWORD timeoutMs) {
    Unlock();
    if (!name || !name[0]) return false;
    m_handle = CreateMediumIlMutex(name, FALSE, nullptr);
    if (!m_handle) return false;

    DWORD w = WaitForSingleObject(m_handle, timeoutMs);
    if (w == WAIT_OBJECT_0 || w == WAIT_ABANDONED) {
        m_locked = true;
        return true;
    }
    CloseHandle(m_handle);
    m_handle = nullptr;
    m_locked = false;
    return false;
}

void ScopedNamedMutex::Unlock() noexcept {
    if (m_handle) {
        if (m_locked) {
            ReleaseMutex(m_handle);
            m_locked = false;
        }
        CloseHandle(m_handle);
        m_handle = nullptr;
    }
}

bool IsWindowsSafeMode() {
    return GetSystemMetrics(SM_CLEANBOOT) != 0;
}

bool IsBootBypassKeyHeld() {
    bool lctrl  = (GetAsyncKeyState(VK_LCONTROL) & 0x8000) != 0;
    bool lshift = (GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0;
    return lctrl && lshift;
}

bool IsCurrentProcessElevated() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD size = 0;
    bool elevated = false;
    if (GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &size)) {
        elevated = (elev.TokenIsElevated != 0);
    }
    CloseHandle(hToken);
    return elevated;
}

bool IsProcessAlive(DWORD pid) {
    if (pid == 0) return false;
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!h) {
        return GetLastError() == ERROR_ACCESS_DENIED; // Alive but elevated/protected
    }
    DWORD w = WaitForSingleObject(h, 0);
    CloseHandle(h);
    return w == WAIT_TIMEOUT;
}

StartupWatchdog::StartupWatchdog() {
    m_statePath = GetSaeotDataDir() + L"\\watchdog.state";
}

bool StartupWatchdog::RecordStartAndCheckHealthy() {
    ScopedNamedMutex lock(kMutexConfigIniName, 3000);
    ULONGLONG nowSec = GetTickCount64() / 1000ULL;
    UINT activeDirty = GetPrivateProfileIntW(L"Watchdog", L"UncleanActive", 0, m_statePath.c_str());
    UINT failCount   = GetPrivateProfileIntW(L"Watchdog", L"RecentCrashCount", 0, m_statePath.c_str());

    wchar_t lastBuf[64] = {};
    GetPrivateProfileStringW(L"Watchdog", L"LastStartSec", L"0", lastBuf, 64, m_statePath.c_str());
    ULONGLONG lastSec = _wcstoui64(lastBuf, nullptr, 10);

    if (activeDirty != 0 && nowSec >= lastSec && (nowSec - lastSec) <= 60ULL) {
        failCount++;
    } else if (nowSec < lastSec || (nowSec - lastSec) > 60ULL) {
        failCount = (activeDirty != 0) ? 1 : 0;
    }

    wchar_t buf[64] = {};
    swprintf_s(buf, L"%llu", nowSec);
    WritePrivateProfileStringW(L"Watchdog", L"LastStartSec", buf, m_statePath.c_str());
    swprintf_s(buf, L"%u", failCount);
    WritePrivateProfileStringW(L"Watchdog", L"RecentCrashCount", buf, m_statePath.c_str());
    WritePrivateProfileStringW(L"Watchdog", L"UncleanActive", L"1", m_statePath.c_str());

    if (failCount >= 3) {
        LogMessage(L"Watchdog", L"CRASH LOOP DETECTED (%u unclean starts in 60s). Entering Safe Bypass Mode!", failCount);
        return false;
    }
    return true;
}

void StartupWatchdog::RecordCleanShutdown() {
    ScopedNamedMutex lock(kMutexConfigIniName, 3000);
    WritePrivateProfileStringW(L"Watchdog", L"UncleanActive", L"0", m_statePath.c_str());
    WritePrivateProfileStringW(L"Watchdog", L"RecentCrashCount", L"0", m_statePath.c_str());
}

void StartupWatchdog::Reset() {
    RecordCleanShutdown();
}

static std::wstring GetUserRegistryBackupPath() {
    return GetSaeotUserDataDir() + L"\\native_registry_backup.ini";
}

static std::wstring GetSystemRegistryBackupPath() {
    return GetSaeotDataDir() + L"\\native_registry_backup.ini";
}

static std::wstring GetRegistryBackupPath() {
    std::wstring userPath = GetUserRegistryBackupPath();
    if (GetFileAttributesW(userPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return userPath;
    }
    std::wstring sysPath = GetSystemRegistryBackupPath();
    if (GetFileAttributesW(sysPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return sysPath;
    }
    return userPath;
}

static constexpr const wchar_t* kAvalonRootPath = L"Software\\Microsoft\\Avalon.Graphics";
static constexpr const wchar_t* kFontSubstitutesSubKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes";

static std::wstring EncodeIniUnicode(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t ch : s) {
        if (ch == L'\\' || static_cast<uint16_t>(ch) >= 0x80u || ch < 0x20) {
            wchar_t hex[8]{};
            swprintf_s(hex, L"\\u%04X", static_cast<unsigned int>(static_cast<uint16_t>(ch)));
            out += hex;
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

static std::wstring DecodeIniUnicode(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 5 < s.size() && (s[i + 1] == L'u' || s[i + 1] == L'U')) {
            unsigned int code = 0;
            bool ok = true;
            for (size_t k = 0; k < 4; ++k) {
                wchar_t h = s[i + 2 + k];
                code <<= 4;
                if (h >= L'0' && h <= L'9')      code |= static_cast<unsigned int>(h - L'0');
                else if (h >= L'a' && h <= L'f') code |= static_cast<unsigned int>(h - L'a' + 10);
                else if (h >= L'A' && h <= L'F') code |= static_cast<unsigned int>(h - L'A' + 10);
                else { ok = false; break; }
            }
            if (ok) {
                out.push_back(static_cast<wchar_t>(code));
                i += 5;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

static std::wstring GetRebootPendingMarkerPath(bool systemDir) {
    return (systemDir ? GetSaeotDataDir() : GetSaeotUserDataDir()) + L"\\reboot_pending.ini";
}

void MarkLegacyRebootPendingForCurrentBoot(const std::wstring& reasonSummary, bool restoredToNative) {
    const uint64_t bootId = GetCurrentOsBootId();
    wchar_t idBuf[32]{};
    swprintf_s(idBuf, L"%llu", static_cast<unsigned long long>(bootId));
    const std::wstring encSummary = EncodeIniUnicode(reasonSummary);

    const std::wstring userPath = GetRebootPendingMarkerPath(false);
    const std::wstring sysPath  = GetRebootPendingMarkerPath(true);
    auto writeOne = [&](const std::wstring& p) {
        WritePrivateProfileStringW(L"Reboot", L"BootId", idBuf, p.c_str());
        WritePrivateProfileStringW(L"Reboot", L"Restored", restoredToNative ? L"1" : L"0", p.c_str());
        WritePrivateProfileStringW(L"Reboot", L"Summary", encSummary.c_str(), p.c_str());
    };
    writeOne(userPath);
    if (_wcsicmp(userPath.c_str(), sysPath.c_str()) != 0) {
        writeOne(sysPath);
    }
}

bool IsLegacyRebootPendingInCurrentBoot(std::wstring* outReasonSummary, bool* outRestoredToNative) {
    if (outReasonSummary) outReasonSummary->clear();
    if (outRestoredToNative) *outRestoredToNative = false;

    const uint64_t curBootId = GetCurrentOsBootId();
    const std::wstring paths[2] = { GetRebootPendingMarkerPath(false), GetRebootPendingMarkerPath(true) };
    bool found = false;
    bool staleDetected = false;

    for (const auto& p : paths) {
        if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        wchar_t idBuf[64]{};
        GetPrivateProfileStringW(L"Reboot", L"BootId", L"", idBuf, _countof(idBuf), p.c_str());
        uint64_t savedId = _wcstoui64(idBuf, nullptr, 10);
        if (savedId != 0 && savedId == curBootId) {
            if (!found) {
                found = true;
                if (outRestoredToNative) {
                    *outRestoredToNative = (GetPrivateProfileIntW(L"Reboot", L"Restored", 0, p.c_str()) != 0);
                }
                if (outReasonSummary) {
                    wchar_t sumBuf[1024]{};
                    GetPrivateProfileStringW(L"Reboot", L"Summary", L"", sumBuf, _countof(sumBuf), p.c_str());
                    *outReasonSummary = DecodeIniUnicode(sumBuf);
                }
            }
        } else {
            staleDetected = true;
        }
    }
    if (!found && staleDetected) {
        ClearLegacyRebootPendingMarker();
    }
    return found;
}

void ClearLegacyRebootPendingMarker() {
    DeleteFileW(GetRebootPendingMarkerPath(false).c_str());
    DeleteFileW(GetRebootPendingMarkerPath(true).c_str());
}

struct LegacyWinUiMetricBackup {
    std::wstring face[7];
    BYTE         charSet[7]{};
    LONG         height96[7]{}; // Authentic pre-saeot lfHeight normalized to 96 DPI (e.g. -12 for 9 pt)
    int          captionBarH96   = 0;
    int          smCaptionBarH96 = 0;
    int          menuBarH96      = 0;
    bool         hasHeights      = false;
    bool         valid           = false;
};

static constexpr const wchar_t* kWmIniFaceKeys[6] = {
    L"CaptionFace", L"SmCaptionFace", L"MenuFace", L"MessageFace", L"StatusFace", L"IconFace"
};
static constexpr const wchar_t* kWmIniCsKeys[6] = {
    L"CaptionCharSet", L"SmCaptionCharSet", L"MenuCharSet", L"MessageCharSet", L"StatusCharSet", L"IconCharSet"
};
static constexpr const wchar_t* kWmIniHeight96Keys[6] = {
    L"CaptionHeight96", L"SmCaptionHeight96", L"MenuHeight96", L"MessageHeight96", L"StatusHeight96", L"IconHeight96"
};

static UINT QuerySystemDpiForMetrics() noexcept {
    using PFN_GetDpiForSystem = UINT(WINAPI*)();
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    auto pGetSysDpi = hUser ? reinterpret_cast<PFN_GetDpiForSystem>(GetProcAddress(hUser, "GetDpiForSystem")) : nullptr;
    UINT dpi = pGetSysDpi ? pGetSysDpi() : 96u;
    if (dpi < 72u || dpi > 576u) dpi = 96u;
    return dpi;
}

static bool QueryMetricsAt96Dpi(NONCLIENTMETRICSW& outNcm, bool& outHaveNcm, LOGFONTW& outIcon, bool& outHaveIcon) noexcept {
    using PFN_SpiForDpi = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    auto pSpiForDpi = hUser ? reinterpret_cast<PFN_SpiForDpi>(GetProcAddress(hUser, "SystemParametersInfoForDpi")) : nullptr;

    outNcm = {};
    outNcm.cbSize = sizeof(outNcm);
    outIcon = {};
    outHaveNcm = false;
    outHaveIcon = false;

    if (pSpiForDpi) {
        outHaveNcm  = (pSpiForDpi(SPI_GETNONCLIENTMETRICS, sizeof(outNcm), &outNcm, 0, 96u) != FALSE);
        outHaveIcon = (pSpiForDpi(SPI_GETICONTITLELOGFONT, sizeof(outIcon), &outIcon, 0, 96u) != FALSE);
    }
    if (!outHaveNcm || !outHaveIcon) {
        const UINT sysDpi = QuerySystemDpiForMetrics();
        if (!outHaveNcm && SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(outNcm), &outNcm, 0) != FALSE) {
            outHaveNcm = true;
            if (sysDpi != 96u) {
                outNcm.lfCaptionFont.lfHeight   = MulDiv(outNcm.lfCaptionFont.lfHeight, 96, static_cast<int>(sysDpi));
                outNcm.lfSmCaptionFont.lfHeight = MulDiv(outNcm.lfSmCaptionFont.lfHeight, 96, static_cast<int>(sysDpi));
                outNcm.lfMenuFont.lfHeight      = MulDiv(outNcm.lfMenuFont.lfHeight, 96, static_cast<int>(sysDpi));
                outNcm.lfMessageFont.lfHeight   = MulDiv(outNcm.lfMessageFont.lfHeight, 96, static_cast<int>(sysDpi));
                outNcm.lfStatusFont.lfHeight    = MulDiv(outNcm.lfStatusFont.lfHeight, 96, static_cast<int>(sysDpi));
                outNcm.iCaptionHeight           = MulDiv(outNcm.iCaptionHeight, 96, static_cast<int>(sysDpi));
                outNcm.iSmCaptionHeight         = MulDiv(outNcm.iSmCaptionHeight, 96, static_cast<int>(sysDpi));
                outNcm.iMenuHeight              = MulDiv(outNcm.iMenuHeight, 96, static_cast<int>(sysDpi));
            }
        }
        if (!outHaveIcon && SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(outIcon), &outIcon, 0) != FALSE) {
            outHaveIcon = true;
            if (sysDpi != 96u) {
                outIcon.lfHeight = MulDiv(outIcon.lfHeight, 96, static_cast<int>(sysDpi));
            }
        }
    }
    return outHaveNcm || outHaveIcon;
}
static constexpr WinUiFontComponent kWmComponents[6] = {
    WinUiFontComponent::Caption,
    WinUiFontComponent::SmallCaption,
    WinUiFontComponent::Menu,
    WinUiFontComponent::Message,
    WinUiFontComponent::Status,
    WinUiFontComponent::Icon
};
static constexpr const wchar_t* kWmShortLabels[6] = {
    L"Caption", L"SmallCaption", L"Menu", L"Message", L"Status", L"Icon"
};

static bool IsSafeLocalizedOsUiFace(const std::wstring& face) {
    if (face.empty()) return false;
    std::wstring low = face;
    for (wchar_t& c : low) c = static_cast<wchar_t>(std::towlower(c));
    return low == L"맑은 고딕" || low == L"malgun gothic" ||
           low == L"yu gothic ui" || low == L"meiryo ui" || low == L"ms ui gothic" ||
           low == L"microsoft yahei ui" || low == L"微软雅黑" ||
           low == L"microsoft jhenghei ui" || low == L"微軟正黑體";
}

static std::vector<std::wstring> BuildManagedFontSubstituteKeys(const std::wstring nativeFonts[7]) {
    std::vector<std::wstring> keys = {
        L"MS Shell Dlg",
        L"MS Shell Dlg 2",
        L"MS Sans Serif",
        L"Microsoft Sans Serif",
        L"Segoe UI"
    };
    auto addUnique = [&](const std::wstring& k) {
        std::wstring t = TrimFontName(k);
        if (t.empty()) return;
        for (const auto& ex : keys) {
            if (_wcsicmp(ex.c_str(), t.c_str()) == 0) return;
        }
        keys.push_back(std::move(t));
    };
    // Also include the OS's authentic localized UI font (e.g. "맑은 고딕" / "Malgun Gothic" on Korean Windows)
    for (size_t i = 0; i < 7; ++i) {
        if (IsSafeLocalizedOsUiFace(nativeFonts[i])) {
            addUnique(nativeFonts[i]);
            if (_wcsicmp(nativeFonts[i].c_str(), L"맑은 고딕") == 0) {
                addUnique(L"Malgun Gothic");
            } else if (_wcsicmp(nativeFonts[i].c_str(), L"Malgun Gothic") == 0) {
                addUnique(L"맑은 고딕");
            }
        }
    }
    return keys;
}

static bool ReadRegSzValue(HKEY rootKey, const wchar_t* subKey, const wchar_t* valName, std::wstring& outVal) {
    outVal.clear();
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(rootKey, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    DWORD type = 0;
    DWORD bytes = 0;
    bool ok = false;
    if (RegQueryValueExW(hKey, valName, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && bytes >= sizeof(wchar_t) && bytes <= 1024u) {
        std::wstring buf(bytes / sizeof(wchar_t) + 1u, L'\0');
        DWORD sz = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
        if (RegQueryValueExW(hKey, valName, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &sz) == ERROR_SUCCESS) {
            outVal = TrimFontName(std::wstring(buf.c_str()));
            ok = true;
        }
    }
    RegCloseKey(hKey);
    return ok;
}

struct FontSubKeyBackupEntry {
    std::wstring keyName;
    bool         existed = false;
    std::wstring origValue;
};

static std::vector<FontSubKeyBackupEntry> LoadFontSubstitutesBackup(const std::wstring& backupPath) {
    std::vector<FontSubKeyBackupEntry> out;
    if (GetPrivateProfileIntW(L"FontSubstitutes", L"BackedUp", 0, backupPath.c_str()) == 0) {
        return out;
    }
    const int count = GetPrivateProfileIntW(L"FontSubstitutes", L"Count", 0, backupPath.c_str());
    if (count <= 0 || count > 64) return out;
    out.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        wchar_t kName[32]{}, hName[32]{}, vName[32]{};
        swprintf_s(kName, L"Key_%d", i);
        swprintf_s(hName, L"Has_%d", i);
        swprintf_s(vName, L"Val_%d", i);
        wchar_t kBuf[256]{}, vBuf[256]{};
        GetPrivateProfileStringW(L"FontSubstitutes", kName, L"", kBuf, _countof(kBuf), backupPath.c_str());
        std::wstring key = DecodeIniUnicode(kBuf);
        if (key.empty()) continue;
        FontSubKeyBackupEntry e{};
        e.keyName = std::move(key);
        e.existed = (GetPrivateProfileIntW(L"FontSubstitutes", hName, 0, backupPath.c_str()) != 0);
        if (e.existed) {
            GetPrivateProfileStringW(L"FontSubstitutes", vName, L"", vBuf, _countof(vBuf), backupPath.c_str());
            e.origValue = DecodeIniUnicode(vBuf);
        }
        out.push_back(std::move(e));
    }
    return out;
}

static void EnsureFontSubstitutesBackedUpLocked(
    const std::wstring& backupPath,
    HKEY subsRootKey,
    const wchar_t* subsSubKey,
    const std::vector<std::wstring>& managedKeys)
{
    auto existing = LoadFontSubstitutesBackup(backupPath);
    bool changed = (GetPrivateProfileIntW(L"FontSubstitutes", L"BackedUp", 0, backupPath.c_str()) == 0);

    for (const auto& mk : managedKeys) {
        bool already = false;
        for (const auto& ex : existing) {
            if (_wcsicmp(ex.keyName.c_str(), mk.c_str()) == 0) {
                already = true;
                break;
            }
        }
        if (already) continue;

        FontSubKeyBackupEntry e{};
        e.keyName = mk;
        e.existed = ReadRegSzValue(subsRootKey, subsSubKey, mk.c_str(), e.origValue);
        existing.push_back(std::move(e));
        changed = true;
    }

    if (!changed) return;
    WritePrivateProfileStringW(L"FontSubstitutes", L"BackedUp", L"1", backupPath.c_str());
    wchar_t cntBuf[32]{};
    swprintf_s(cntBuf, L"%zu", existing.size());
    WritePrivateProfileStringW(L"FontSubstitutes", L"Count", cntBuf, backupPath.c_str());
    for (size_t i = 0; i < existing.size(); ++i) {
        wchar_t kName[32]{}, hName[32]{}, vName[32]{};
        swprintf_s(kName, L"Key_%zu", i);
        swprintf_s(hName, L"Has_%zu", i);
        swprintf_s(vName, L"Val_%zu", i);
        const std::wstring encK = EncodeIniUnicode(existing[i].keyName);
        WritePrivateProfileStringW(L"FontSubstitutes", kName, encK.c_str(), backupPath.c_str());
        WritePrivateProfileStringW(L"FontSubstitutes", hName, existing[i].existed ? L"1" : L"0", backupPath.c_str());
        if (existing[i].existed) {
            const std::wstring encV = EncodeIniUnicode(existing[i].origValue);
            WritePrivateProfileStringW(L"FontSubstitutes", vName, encV.c_str(), backupPath.c_str());
        }
    }
}

static LegacyWinUiMetricBackup LoadWindowMetricsBackupLocked(const std::wstring& backupPath) {
    LegacyWinUiMetricBackup out{};
    if (GetPrivateProfileIntW(L"WindowMetrics", L"BackedUp", 0, backupPath.c_str()) == 0) {
        return out;
    }
    out.hasHeights = (GetPrivateProfileIntW(L"WindowMetrics", L"HeightBackedUp", 0, backupPath.c_str()) != 0);
    for (int i = 0; i < 6; ++i) {
        wchar_t fBuf[256]{};
        GetPrivateProfileStringW(L"WindowMetrics", kWmIniFaceKeys[i], L"", fBuf, _countof(fBuf), backupPath.c_str());
        const size_t slotIdx = static_cast<size_t>(kWmComponents[i]);
        out.face[slotIdx] = DecodeIniUnicode(fBuf);
        out.charSet[slotIdx] = static_cast<BYTE>(GetPrivateProfileIntW(L"WindowMetrics", kWmIniCsKeys[i], DEFAULT_CHARSET, backupPath.c_str()));
        if (out.hasHeights) {
            out.height96[slotIdx] = static_cast<LONG>(GetPrivateProfileIntW(L"WindowMetrics", kWmIniHeight96Keys[i], -12, backupPath.c_str()));
        }
    }
    if (out.hasHeights) {
        out.captionBarH96   = GetPrivateProfileIntW(L"WindowMetrics", L"CaptionBarH96", 0, backupPath.c_str());
        out.smCaptionBarH96 = GetPrivateProfileIntW(L"WindowMetrics", L"SmCaptionBarH96", 0, backupPath.c_str());
        out.menuBarH96      = GetPrivateProfileIntW(L"WindowMetrics", L"MenuBarH96", 0, backupPath.c_str());
    }
    // SystemUi defaults to the OS's authentic Message/Caption font (e.g. "맑은 고딕" on KO Windows, "Segoe UI" on EN)
    out.face[static_cast<size_t>(WinUiFontComponent::SystemUi)] =
        !out.face[static_cast<size_t>(WinUiFontComponent::Message)].empty()
            ? out.face[static_cast<size_t>(WinUiFontComponent::Message)]
            : L"Segoe UI";
    out.charSet[static_cast<size_t>(WinUiFontComponent::SystemUi)] =
        out.charSet[static_cast<size_t>(WinUiFontComponent::Message)];
    out.height96[static_cast<size_t>(WinUiFontComponent::SystemUi)] =
        out.height96[static_cast<size_t>(WinUiFontComponent::Message)];
    out.valid = !out.face[static_cast<size_t>(WinUiFontComponent::Message)].empty() ||
                !out.face[static_cast<size_t>(WinUiFontComponent::Caption)].empty();
    return out;
}

static void EnsureWindowMetricsBackedUpLocked(const std::wstring& backupPath) {
    const bool facesBackedUp   = (GetPrivateProfileIntW(L"WindowMetrics", L"BackedUp", 0, backupPath.c_str()) != 0);
    const bool heightsBackedUp = (GetPrivateProfileIntW(L"WindowMetrics", L"HeightBackedUp", 0, backupPath.c_str()) != 0);
    if (facesBackedUp && heightsBackedUp) {
        return; // Never overwrite original native WindowMetrics backup!
    }
    NONCLIENTMETRICSW ncm{};
    LOGFONTW iconLf{};
    bool haveNcm = false, haveIcon = false;
    if (!QueryMetricsAt96Dpi(ncm, haveNcm, iconLf, haveIcon)) return;

    const LOGFONTW* lfs[6] = {
        haveNcm ? &ncm.lfCaptionFont : nullptr,
        haveNcm ? &ncm.lfSmCaptionFont : nullptr,
        haveNcm ? &ncm.lfMenuFont : nullptr,
        haveNcm ? &ncm.lfMessageFont : nullptr,
        haveNcm ? &ncm.lfStatusFont : nullptr,
        haveIcon ? &iconLf : nullptr
    };
    if (!facesBackedUp) {
        WritePrivateProfileStringW(L"WindowMetrics", L"BackedUp", L"1", backupPath.c_str());
        for (int i = 0; i < 6; ++i) {
            std::wstring face = L"Segoe UI";
            BYTE cs = DEFAULT_CHARSET;
            if (lfs[i]) {
                std::wstring f = TrimFontName(std::wstring(lfs[i]->lfFaceName, wcsnlen(lfs[i]->lfFaceName, LF_FACESIZE)));
                if (!f.empty()) face = std::move(f);
                cs = lfs[i]->lfCharSet;
            }
            const std::wstring enc = EncodeIniUnicode(face);
            WritePrivateProfileStringW(L"WindowMetrics", kWmIniFaceKeys[i], enc.c_str(), backupPath.c_str());
            wchar_t csBuf[16]{};
            swprintf_s(csBuf, L"%u", static_cast<unsigned int>(cs));
            WritePrivateProfileStringW(L"WindowMetrics", kWmIniCsKeys[i], csBuf, backupPath.c_str());
        }
    }
    if (!heightsBackedUp) {
        WritePrivateProfileStringW(L"WindowMetrics", L"HeightBackedUp", L"1", backupPath.c_str());
        for (int i = 0; i < 6; ++i) {
            const LONG h96 = (lfs[i] && lfs[i]->lfHeight != 0) ? lfs[i]->lfHeight : -12;
            wchar_t hBuf[24]{};
            swprintf_s(hBuf, L"%ld", h96);
            WritePrivateProfileStringW(L"WindowMetrics", kWmIniHeight96Keys[i], hBuf, backupPath.c_str());
        }
        if (haveNcm) {
            wchar_t bBuf[24]{};
            swprintf_s(bBuf, L"%d", ncm.iCaptionHeight);
            WritePrivateProfileStringW(L"WindowMetrics", L"CaptionBarH96", bBuf, backupPath.c_str());
            swprintf_s(bBuf, L"%d", ncm.iSmCaptionHeight);
            WritePrivateProfileStringW(L"WindowMetrics", L"SmCaptionBarH96", bBuf, backupPath.c_str());
            swprintf_s(bBuf, L"%d", ncm.iMenuHeight);
            WritePrivateProfileStringW(L"WindowMetrics", L"MenuBarH96", bBuf, backupPath.c_str());
        }
    }
}

static void MirrorBackupToSystemPathLocked(const std::wstring& backupPath) {
    std::wstring sysPath = GetSystemRegistryBackupPath();
    if (_wcsicmp(backupPath.c_str(), sysPath.c_str()) != 0) {
        CopyFileW(backupPath.c_str(), sysPath.c_str(), FALSE);
    }
}

struct DesiredSubEntry {
    std::wstring keyName;
    bool         shouldExist = false;
    std::wstring desiredVal;
};

static FontUnicodeRegionMask RequiredScriptMaskForFontSubstituteKey(const std::wstring& keyName) noexcept {
    std::wstring low = keyName;
    for (wchar_t& c : low) c = static_cast<wchar_t>(std::towlower(c));
    if (low == L"맑은 고딕" || low == L"malgun gothic") {
        return FontRegionBit(FontUnicodeRegion::Hangul);
    }
    if (low == L"yu gothic ui" || low == L"meiryo ui" || low == L"ms ui gothic") {
        return FontRegionBit(FontUnicodeRegion::JapaneseKana) |
               FontRegionBit(FontUnicodeRegion::CjkKanjiJp);
    }
    if (low == L"microsoft yahei ui" || low == L"微软雅黑") {
        return FontRegionBit(FontUnicodeRegion::CjkHanziSc);
    }
    if (low == L"microsoft jhenghei ui" || low == L"微軟正黑體") {
        return FontRegionBit(FontUnicodeRegion::CjkHanjaTc);
    }
    if (low == L"segoe ui" || low == L"ms shell dlg" || low == L"ms shell dlg 2" ||
        low == L"ms sans serif" || low == L"microsoft sans serif") {
        return FontRegionBit(FontUnicodeRegion::LatinBasic);
    }
    return 0u;
}

static std::vector<DesiredSubEntry> ComputeDesiredFontSubstitutesPlan(
    const FontSubstitutionSettings& settings,
    bool isSaeotEnabled,
    const std::vector<FontSubKeyBackupEntry>& backups)
{
    std::vector<DesiredSubEntry> plan;
    plan.reserve(backups.size());

    for (const auto& b : backups) {
        DesiredSubEntry d{};
        d.keyName = b.keyName;
        // Start with exact original native Windows state
        d.shouldExist = b.existed;
        d.desiredVal  = b.origValue;

        if (isSaeotEnabled && settings.enabled) {
            std::wstring target;
            if (ResolveFontSubstitutionFromSettings(settings, b.keyName, 0u, target) &&
                !target.empty() && target.size() < LF_FACESIZE &&
                !AreSameFontFamilyByAlias(b.keyName, target)) {
                // Protect Windows kernel GDI FontLink chains (e.g. Segoe UI -> MALGUN.TTF,Malgun Gothic):
                // never remap a localized OS fallback key in HKLM\...\FontSubstitutes to a target font
                // that lacks that key's native script (hooked apps still substitute at runtime with full
                // per-glyph fallback back to the pre-substitution OS font!).
                const FontUnicodeRegionMask reqMask = RequiredScriptMaskForFontSubstituteKey(b.keyName);
                const FontUnicodeRegionMask targetRegions = (reqMask != 0u) ? GetInstalledFontUnicodeRegions(target) : 0u;
                if (reqMask == 0u || targetRegions == 0u || (targetRegions & reqMask) == reqMask) {
                    d.shouldExist = true;
                    d.desiredVal  = target;
                }
            }
        }
        plan.push_back(std::move(d));
    }
    return plan;
}

static LegacySystemFontSyncResult SyncLegacySystemFontsCoreLocked(
    const FontSubstitutionSettings& settings,
    bool isSaeotEnabled,
    HKEY subsRootKey,
    const wchar_t* subsSubKey,
    const std::wstring& backupPath,
    bool applyLiveSpi,
    const std::wstring* nativeFontsOverride)
{
    LegacySystemFontSyncResult res{};
    res.restoredToNative = (!isSaeotEnabled || !settings.enabled);

    // 1. Ensure original WindowMetrics + FontSubstitutes are backed up ONCE before touching anything!
    if (applyLiveSpi) {
        EnsureWindowMetricsBackedUpLocked(backupPath);
    }

    std::wstring nativeFonts[7];
    LegacyWinUiMetricBackup wmBackup{};
    if (nativeFontsOverride) {
        for (size_t i = 0; i < 7; ++i) {
            nativeFonts[i] = nativeFontsOverride[i].empty() ? L"Segoe UI" : nativeFontsOverride[i];
            wmBackup.face[i] = nativeFonts[i];
            wmBackup.charSet[i] = DEFAULT_CHARSET;
        }
        wmBackup.valid = true;
    } else {
        wmBackup = LoadWindowMetricsBackupLocked(backupPath);
        if (wmBackup.valid) {
            for (size_t i = 0; i < 7; ++i) {
                nativeFonts[i] = wmBackup.face[i].empty() ? L"Segoe UI" : wmBackup.face[i];
            }
        } else {
            QueryNativeWinUiComponentFonts(nativeFonts);
        }
    }

    const auto managedKeys = BuildManagedFontSubstituteKeys(nativeFonts);
    EnsureFontSubstitutesBackedUpLocked(backupPath, subsRootKey, subsSubKey, managedKeys);
    const auto subBackups = LoadFontSubstitutesBackup(backupPath);
    if (applyLiveSpi) {
        MirrorBackupToSystemPathLocked(backupPath);
    }

    // 2. Sync HKCU\Control Panel\Desktop\WindowMetrics via SystemParametersInfoW
    if (applyLiveSpi && wmBackup.valid) {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        const bool haveNcm = (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0) != FALSE);
        LOGFONTW iconLf{};
        const bool haveIcon = (SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(iconLf), &iconLf, 0) != FALSE);

        const UINT sysDpi = QuerySystemDpiForMetrics();
        bool ncmChanged = false;
        bool iconChanged = false;
        std::wstring changedWmList;

        auto applyOneLf = [&](LOGFONTW& lf, int idx, bool& flagChanged) {
            const WinUiFontComponent comp = kWmComponents[idx];
            const size_t slotIdx = static_cast<size_t>(comp);
            const std::wstring& origFace = nativeFonts[slotIdx];
            std::wstring desiredFace = origFace;
            BYTE desiredCs = wmBackup.charSet[slotIdx];

            if (isSaeotEnabled && settings.enabled) {
                std::wstring resolved;
                if (ResolveWinUiComponentFontFromSettings(settings, comp, origFace, resolved) &&
                    !resolved.empty() && resolved.size() < LF_FACESIZE) {
                    desiredFace = resolved;
                    desiredCs = DEFAULT_CHARSET;
                }
            }

            LONG desiredHeight = lf.lfHeight;
            const int cfgSizePt = (isSaeotEnabled && settings.IsWinUiEffective())
                ? ResolveEffectiveWinUiComponentFontSizePt(settings, comp)
                : 0;
            if (cfgSizePt > 0) {
                desiredHeight = -MulDiv(cfgSizePt, static_cast<int>(sysDpi), 72);
            } else if (wmBackup.hasHeights && wmBackup.height96[slotIdx] != 0) {
                desiredHeight = MulDiv(wmBackup.height96[slotIdx], static_cast<int>(sysDpi), 96);
            }

            std::wstring curFace = TrimFontName(std::wstring(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE)));
            const bool faceDiffers   = (_wcsicmp(curFace.c_str(), desiredFace.c_str()) != 0);
            const bool heightDiffers = (desiredHeight != 0 && lf.lfHeight != desiredHeight);
            const bool staleWidth    = (isSaeotEnabled && settings.enabled && lf.lfWidth != 0);
            if (faceDiffers || heightDiffers || staleWidth) {
                std::memset(lf.lfFaceName, 0, sizeof(lf.lfFaceName));
                wcsncpy_s(lf.lfFaceName, desiredFace.c_str(), _TRUNCATE);
                if (desiredHeight != 0) lf.lfHeight = desiredHeight;
                lf.lfWidth   = 0;
                lf.lfCharSet = desiredCs;
                flagChanged = true;
                if (!changedWmList.empty()) changedWmList += L", ";
                changedWmList += kWmShortLabels[idx];
            }
        };

        auto syncBarHeight = [&](int& barField, int origBarH96, const LOGFONTW& lf, int cfgSizePt, bool& flagChanged) {
            if (!wmBackup.hasHeights || origBarH96 <= 0) return;
            const int origAtDpi = MulDiv(origBarH96, static_cast<int>(sysDpi), 96);
            int desiredBar = origAtDpi;
            if (cfgSizePt > 0) {
                const int minForFont = std::abs(lf.lfHeight) + MulDiv(10, static_cast<int>(sysDpi), 96);
                if (minForFont > desiredBar) desiredBar = minForFont;
            }
            if (barField != desiredBar) {
                barField = desiredBar;
                flagChanged = true;
            }
        };

        if (haveNcm) {
            applyOneLf(ncm.lfCaptionFont,   0, ncmChanged);
            applyOneLf(ncm.lfSmCaptionFont, 1, ncmChanged);
            applyOneLf(ncm.lfMenuFont,      2, ncmChanged);
            applyOneLf(ncm.lfMessageFont,   3, ncmChanged);
            applyOneLf(ncm.lfStatusFont,    4, ncmChanged);

            const int capSz   = (isSaeotEnabled && settings.IsWinUiEffective()) ? ResolveEffectiveWinUiComponentFontSizePt(settings, WinUiFontComponent::Caption) : 0;
            const int smCapSz = (isSaeotEnabled && settings.IsWinUiEffective()) ? ResolveEffectiveWinUiComponentFontSizePt(settings, WinUiFontComponent::SmallCaption) : 0;
            const int menuSz  = (isSaeotEnabled && settings.IsWinUiEffective()) ? ResolveEffectiveWinUiComponentFontSizePt(settings, WinUiFontComponent::Menu) : 0;
            syncBarHeight(ncm.iCaptionHeight,   wmBackup.captionBarH96,   ncm.lfCaptionFont,   capSz,   ncmChanged);
            syncBarHeight(ncm.iSmCaptionHeight, wmBackup.smCaptionBarH96, ncm.lfSmCaptionFont, smCapSz, ncmChanged);
            syncBarHeight(ncm.iMenuHeight,      wmBackup.menuBarH96,      ncm.lfMenuFont,      menuSz,  ncmChanged);
        }
        if (haveIcon) {
            applyOneLf(iconLf, 5, iconChanged);
        }

        if (ncmChanged) {
            if (SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(ncm), &ncm, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)) {
                res.windowMetricsChanged = true;
            }
        }
        if (iconChanged) {
            if (SystemParametersInfoW(SPI_SETICONTITLELOGFONT, sizeof(iconLf), &iconLf, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)) {
                res.windowMetricsChanged = true;
            }
        }
        if (res.windowMetricsChanged && !changedWmList.empty()) {
            res.changedAreas.push_back(L"WindowMetrics (" + changedWmList + L")");
        }
    }

    // 3. Sync HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontSubstitutes (NEVER touches HKLM\Fonts!)
    const auto plan = ComputeDesiredFontSubstitutesPlan(settings, isSaeotEnabled, subBackups);
    std::vector<DesiredSubEntry> diffs;
    for (const auto& d : plan) {
        std::wstring curVal;
        const bool curExists = ReadRegSzValue(subsRootKey, subsSubKey, d.keyName.c_str(), curVal);
        const bool differs = (curExists != d.shouldExist) ||
                             (curExists && d.shouldExist && _wcsicmp(curVal.c_str(), d.desiredVal.c_str()) != 0);
        if (differs) {
            diffs.push_back(d);
        }
    }

    if (!diffs.empty()) {
        HKEY hSub = nullptr;
        LONG openRc = RegCreateKeyExW(subsRootKey, subsSubKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hSub, nullptr);
        if (openRc == ERROR_SUCCESS && hSub) {
            std::wstring changedSubList;
            for (const auto& d : diffs) {
                LONG wrRc = ERROR_SUCCESS;
                if (d.shouldExist) {
                    wrRc = RegSetValueExW(
                        hSub, d.keyName.c_str(), 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(d.desiredVal.c_str()),
                        static_cast<DWORD>((d.desiredVal.size() + 1u) * sizeof(wchar_t)));
                } else {
                    wrRc = RegDeleteValueW(hSub, d.keyName.c_str());
                    if (wrRc == ERROR_FILE_NOT_FOUND) wrRc = ERROR_SUCCESS;
                }
                if (wrRc == ERROR_SUCCESS) {
                    res.fontSubstitutesChanged = true;
                    if (!changedSubList.empty()) changedSubList += L", ";
                    changedSubList += d.keyName;
                }
            }
            RegCloseKey(hSub);
            if (res.fontSubstitutesChanged && !changedSubList.empty()) {
                res.changedAreas.push_back(L"FontSubstitutes (" + changedSubList + L")");
            }
        } else {
            res.needsAdminForSubstitutes = true;
        }
    }

    // ONLY kernel-loaded HKLM\...\FontSubstitutes strictly requires a Windows reboot!
    // HKCU\WindowMetrics applies immediately via SPI_SETNONCLIENTMETRICS(SPIF_SENDCHANGE)
    // and WM_SETTINGCHANGE (at most recommending app/Explorer restart or re-login, never reboot).
    res.rebootRequired = res.fontSubstitutesChanged;
    return res;
}
static constexpr const wchar_t* kAvalonValueNames[] = {
    L"GammaLevel",
    L"EnhancedContrastLevel",
    L"GrayscaleEnhancedContrastLevel",
    L"ClearTypeLevel",
    L"PixelStructure",
    L"TextContrastLevel"
};

static BOOL CALLBACK CollectMonitorDeviceNameProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
    auto* names = reinterpret_cast<std::set<std::wstring>*>(lParam);
    if (!names || !hMon) return TRUE;
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi) && mi.szDevice[0] != L'\0') {
        std::wstring dev(mi.szDevice);
        if (dev.rfind(L"\\\\.\\", 0) == 0) {
            dev = dev.substr(4);
        }
        if (!dev.empty()) {
            names->insert(std::move(dev));
        }
    }
    return TRUE;
}

static std::vector<std::wstring> EnumerateTargetAvalonDisplays() {
    std::set<std::wstring> names;

    // 1. Enumerate every live desktop HMONITOR (supports dual, triple, quad, 6+, DisplayLink, MST & virtual displays
    //    even when adapter indices are non-contiguous such as DISPLAY1, DISPLAY4, DISPLAY7, DISPLAY8!).
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitorDeviceNameProc, reinterpret_cast<LPARAM>(&names));

    // 2. Also scan Windows display devices up to 64 adapters (e.g. \\.\DISPLAY1 -> DISPLAY1)
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    for (DWORD idx = 0; idx < 64 && EnumDisplayDevicesW(nullptr, idx, &dd, 0); ++idx) {
        if ((dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || idx == 0) {
            std::wstring dev(dd.DeviceName);
            if (dev.rfind(L"\\\\.\\", 0) == 0) {
                dev = dev.substr(4);
            }
            if (!dev.empty()) {
                names.insert(dev);
            }
        }
        dd = {};
        dd.cb = sizeof(dd);
    }

    // 3. Any pre-existing Avalon.Graphics display subkeys (up to 128 historical docked/multi-monitor entries)
    HKEY hAvalon = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kAvalonRootPath, 0, KEY_READ, &hAvalon) == ERROR_SUCCESS) {
        wchar_t subName[128]{};
        for (DWORD idx = 0; idx < 128; ++idx) {
            DWORD len = _countof(subName);
            if (RegEnumKeyExW(hAvalon, idx, subName, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                break;
            }
            if (len > 0) {
                names.insert(std::wstring(subName, len));
            }
        }
        RegCloseKey(hAvalon);
    }

    // Always include DISPLAY1 because Chromium's FontUtilWin falls back to DISPLAY1
    // when primary monitor enumeration is virtualized or reconnected!
    names.insert(L"DISPLAY1");
    return std::vector<std::wstring>(names.begin(), names.end());
}

bool NativeRegistryGuard::ContainsDisplayTokenInCsv(const std::wstring& csv, const std::wstring& token) noexcept {
    if (csv.empty() || token.empty()) return false;
    size_t tBegin = 0;
    size_t tEnd = token.size();
    while (tBegin < tEnd && (token[tBegin] == L' ' || token[tBegin] == L'\t')) ++tBegin;
    while (tEnd > tBegin && (token[tEnd - 1u] == L' ' || token[tEnd - 1u] == L'\t')) --tEnd;
    const size_t tLen = tEnd - tBegin;
    if (tLen == 0) return false;

    size_t pos = 0;
    while (pos < csv.size()) {
        size_t comma = csv.find(L',', pos);
        size_t segStart = pos;
        size_t segEnd = (comma == std::wstring::npos) ? csv.size() : comma;
        while (segStart < segEnd && (csv[segStart] == L' ' || csv[segStart] == L'\t')) ++segStart;
        while (segEnd > segStart && (csv[segEnd - 1u] == L' ' || csv[segEnd - 1u] == L'\t')) --segEnd;
        if (segEnd > segStart) {
            const size_t len = segEnd - segStart;
            if (len == tLen && _wcsnicmp(csv.c_str() + segStart, token.c_str() + tBegin, len) == 0) {
                return true;
            }
        }
        pos = (comma == std::wstring::npos) ? csv.size() : (comma + 1u);
    }
    return false;
}

static void BackupSingleAvalonDisplay(const std::wstring& display, const std::wstring& backupPath) {
    std::wstring sec = L"Avalon_" + display;
    if (GetPrivateProfileIntW(sec.c_str(), L"BackedUp", 0, backupPath.c_str()) != 0) {
        return; // Never overwrite original native backup for this display!
    }

    std::wstring subPath = std::wstring(kAvalonRootPath) + L"\\" + display;
    HKEY hDisp = nullptr;
    const bool existed = (RegOpenKeyExW(HKEY_CURRENT_USER, subPath.c_str(), 0, KEY_READ, &hDisp) == ERROR_SUCCESS);

    WritePrivateProfileStringW(sec.c_str(), L"BackedUp", L"1", backupPath.c_str());
    WritePrivateProfileStringW(sec.c_str(), L"Existed", existed ? L"1" : L"0", backupPath.c_str());

    if (existed && hDisp) {
        for (const wchar_t* valName : kAvalonValueNames) {
            DWORD val = 0;
            DWORD type = 0;
            DWORD size = sizeof(val);
            bool has = (RegQueryValueExW(hDisp, valName, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size) == ERROR_SUCCESS && type == REG_DWORD);
            std::wstring hasKey = std::wstring(L"Has_") + valName;
            WritePrivateProfileStringW(sec.c_str(), hasKey.c_str(), has ? L"1" : L"0", backupPath.c_str());
            if (has) {
                wchar_t num[32]{};
                swprintf_s(num, L"%lu", val);
                WritePrivateProfileStringW(sec.c_str(), valName, num, backupPath.c_str());
            }
        }
        RegCloseKey(hDisp);
    }

    // Track display list in [Avalon] Displays=... with exact comma-token matching (prevents
    // "DISPLAY10" from falsely matching "DISPLAY1" on multi-monitor / docked setups!).
    std::wstring existingList(4096u, L'\0');
    DWORD got = GetPrivateProfileStringW(L"Avalon", L"Displays", L"", existingList.data(),
        static_cast<DWORD>(existingList.size()), backupPath.c_str());
    existingList.resize(got);
    if (!NativeRegistryGuard::ContainsDisplayTokenInCsv(existingList, display)) {
        if (!existingList.empty()) existingList += L",";
        existingList += display;
        WritePrivateProfileStringW(L"Avalon", L"Displays", existingList.c_str(), backupPath.c_str());
    }
}

DWORD NativeRegistryGuard::SanitizeFontSmoothingContrast(DWORD raw) noexcept {
    if (raw < kMinFontSmoothingContrast || raw > kMaxFontSmoothingContrast) {
        return kDefaultFontSmoothingContrast;
    }
    return raw;
}

DWORD NativeRegistryGuard::SanitizeFontSmoothingType(DWORD raw) noexcept {
    return (raw == FE_FONTSMOOTHINGSTANDARD || raw == FE_FONTSMOOTHINGCLEARTYPE)
        ? raw
        : static_cast<DWORD>(FE_FONTSMOOTHINGCLEARTYPE);
}

DWORD NativeRegistryGuard::SanitizeFontSmoothingOrientation(DWORD raw) noexcept {
    return (raw == FE_FONTSMOOTHINGORIENTATIONBGR || raw == FE_FONTSMOOTHINGORIENTATIONRGB)
        ? raw
        : static_cast<DWORD>(FE_FONTSMOOTHINGORIENTATIONRGB);
}

static void ApplyDesktopFontSmoothingAtomically(BOOL enableSmooth, DWORD smoothingType, DWORD smoothingContrast, DWORD smoothingOrient) noexcept {
    const DWORD safeType     = NativeRegistryGuard::SanitizeFontSmoothingType(smoothingType);
    const DWORD safeContrast = NativeRegistryGuard::SanitizeFontSmoothingContrast(smoothingContrast);
    const DWORD safeOrient   = NativeRegistryGuard::SanitizeFontSmoothingOrientation(smoothingOrient);

    // Update contrast, orientation, and type BEFORE broadcasting SPIF_SENDCHANGE so running
    // Java/Swing/JetBrains apps (WDesktopProperties.getDesktopAAHints) never observe a torn
    // WM_SETTINGCHANGE with ClearType enabled while SPI_GETFONTSMOOTHINGCONTRAST is invalid (0).
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGCONTRAST, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(safeContrast)), SPIF_UPDATEINIFILE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGORIENTATION, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(safeOrient)), SPIF_UPDATEINIFILE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(safeType)), SPIF_UPDATEINIFILE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHING, enableSmooth, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

AvalonDisplayParams NativeRegistryGuard::ComputeAvalonParamsForConfig(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode) noexcept
{
    AvalonDisplayParams p{};
    p.gammaLevel = static_cast<DWORD>(std::clamp(std::lround(ComputeAvalonGammaForConfig(cfg, boostMode) * 1000.0f), 1000L, 2200L));
    p.enhancedContrastLevel = static_cast<DWORD>(std::clamp(std::lround(ComputeAvalonEnhancedContrastForConfig(cfg, boostMode) * 100.0f), 0L, 400L));
    p.grayscaleEnhancedContrastLevel = static_cast<DWORD>(std::clamp(std::lround(ComputeAvalonGrayscaleContrastForConfig(cfg, boostMode) * 100.0f), 0L, 400L));
    p.clearTypeLevel = static_cast<DWORD>(std::clamp(std::lround(ComputeDirectWriteClearTypeLevel(cfg) * 100.0f), 0L, 100L));
    p.textContrastLevel = (boostMode == kChromiumBoostAll)
        ? static_cast<DWORD>(std::clamp(std::lround(1.0f + cfg.stemDarkeningStrength * 3.5f), 0L, 5L))
        : static_cast<DWORD>(std::clamp(std::lround(1.0f + cfg.stemDarkeningStrength * 2.4f), 0L, 4L));
    p.enableFontSmoothing = (cfg.renderMode != kRenderModeAliasedMono) ? TRUE : FALSE;

    switch (cfg.renderMode) {
        case kRenderModeMacOSClassicLCD:
            p.pixelStructure = 1u; // RGB
            p.fontSmoothingType = FE_FONTSMOOTHINGCLEARTYPE;
            p.fontSmoothingOrientation = FE_FONTSMOOTHINGORIENTATIONRGB;
            break;
        case kRenderModeMacOSClassicLCDBGR:
            p.pixelStructure = 2u; // BGR
            p.fontSmoothingType = FE_FONTSMOOTHINGCLEARTYPE;
            p.fontSmoothingOrientation = FE_FONTSMOOTHINGORIENTATIONBGR;
            break;
        case kRenderModeAliasedMono:
            p.pixelStructure = 0u;
            p.clearTypeLevel = 0u;
            p.fontSmoothingType = FE_FONTSMOOTHINGSTANDARD;
            p.fontSmoothingOrientation = FE_FONTSMOOTHINGORIENTATIONRGB;
            break;
        default:
            p.pixelStructure = 0u; // Flat / Pure Grayscale
            p.fontSmoothingType = FE_FONTSMOOTHINGSTANDARD;
            p.fontSmoothingOrientation = FE_FONTSMOOTHINGORIENTATIONRGB;
            break;
    }
    return p;
}

bool NativeRegistryGuard::BackupNativeSettingsIfNeeded() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    std::wstring backupPath = GetRegistryBackupPath();

    // 1. Back up HKCU\Control Panel\Desktop (only once; never overwrite valid backups!)
    const bool alreadyBackedUp =
        GetPrivateProfileIntW(L"Desktop", L"BackedUp", 0, backupPath.c_str()) != 0 ||
        GetPrivateProfileIntW(L"Desktop", L"FontSmoothingType", 0, backupPath.c_str()) != 0;

    if (!alreadyBackedUp) {
        wchar_t smoothing[16] = L"2";
        DWORD smoothingType   = FE_FONTSMOOTHINGCLEARTYPE;
        DWORD smoothingGamma  = 0;
        DWORD smoothingOrient = FE_FONTSMOOTHINGORIENTATIONRGB;
        bool  hasRegGamma     = false;

        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = 0;
            DWORD size = sizeof(smoothing);
            if (RegQueryValueExW(hKey, L"FontSmoothing", nullptr, &type, reinterpret_cast<LPBYTE>(smoothing), &size) != ERROR_SUCCESS ||
                type != REG_SZ || smoothing[0] == L'\0') {
                wcscpy_s(smoothing, L"2");
            }

            DWORD tmp = 0;
            size = sizeof(DWORD);
            if (RegQueryValueExW(hKey, L"FontSmoothingType", nullptr, &type, reinterpret_cast<LPBYTE>(&tmp), &size) == ERROR_SUCCESS &&
                type == REG_DWORD && size == sizeof(DWORD)) {
                smoothingType = SanitizeFontSmoothingType(tmp);
            }

            size = sizeof(DWORD);
            if (RegQueryValueExW(hKey, L"FontSmoothingGamma", nullptr, &type, reinterpret_cast<LPBYTE>(&tmp), &size) == ERROR_SUCCESS &&
                type == REG_DWORD && size == sizeof(DWORD) &&
                tmp >= kMinFontSmoothingContrast && tmp <= kMaxFontSmoothingContrast) {
                smoothingGamma = tmp;
                hasRegGamma = true;
            }

            size = sizeof(DWORD);
            if (RegQueryValueExW(hKey, L"FontSmoothingOrientation", nullptr, &type, reinterpret_cast<LPBYTE>(&tmp), &size) == ERROR_SUCCESS &&
                type == REG_DWORD && size == sizeof(DWORD)) {
                smoothingOrient = SanitizeFontSmoothingOrientation(tmp);
            }

            RegCloseKey(hKey);
        }

        // Fresh Windows 11 profiles frequently store FontSmoothingGamma=0 in the registry until cttune.exe runs.
        // Fall back to live SPI_GETFONTSMOOTHINGCONTRAST and sanitize to [1000, 2200] (default 1200) so we NEVER
        // archive 0 and later break Java/JetBrains RenderingHints.KEY_TEXT_LCD_CONTRAST on restore!
        if (!hasRegGamma) {
            UINT spiContrast = 0;
            if (SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &spiContrast, 0) &&
                spiContrast >= kMinFontSmoothingContrast && spiContrast <= kMaxFontSmoothingContrast) {
                smoothingGamma = static_cast<DWORD>(spiContrast);
            } else {
                smoothingGamma = kDefaultFontSmoothingContrast;
            }
        }
        smoothingGamma = SanitizeFontSmoothingContrast(smoothingGamma);

        WritePrivateProfileStringW(L"Desktop", L"BackedUp", L"1", backupPath.c_str());
        WritePrivateProfileStringW(L"Desktop", L"FontSmoothing", smoothing, backupPath.c_str());
        wchar_t buf[32] = {};
        swprintf_s(buf, L"%u", smoothingType);
        WritePrivateProfileStringW(L"Desktop", L"FontSmoothingType", buf, backupPath.c_str());
        swprintf_s(buf, L"%u", smoothingGamma);
        WritePrivateProfileStringW(L"Desktop", L"FontSmoothingGamma", buf, backupPath.c_str());
        swprintf_s(buf, L"%u", smoothingOrient);
        WritePrivateProfileStringW(L"Desktop", L"FontSmoothingOrientation", buf, backupPath.c_str());
    } else {
        // Self-heal legacy backup files that previously recorded an invalid FontSmoothingGamma (e.g. 0)
        DWORD backedGamma = GetPrivateProfileIntW(L"Desktop", L"FontSmoothingGamma", 0, backupPath.c_str());
        DWORD safeGamma   = SanitizeFontSmoothingContrast(backedGamma);
        if (safeGamma != backedGamma) {
            wchar_t buf[32] = {};
            swprintf_s(buf, L"%u", safeGamma);
            WritePrivateProfileStringW(L"Desktop", L"FontSmoothingGamma", buf, backupPath.c_str());
        }
    }

    // 2. Back up HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*> for all current displays
    const auto displays = EnumerateTargetAvalonDisplays();
    for (const auto& disp : displays) {
        BackupSingleAvalonDisplay(disp, backupPath);
    }

    // 3. Back up native Windows WindowMetrics & HKLM FontSubstitutes (only once)
    EnsureWindowMetricsBackedUpLocked(backupPath);
    std::wstring nativeFonts[7];
    LegacyWinUiMetricBackup wmB = LoadWindowMetricsBackupLocked(backupPath);
    if (wmB.valid) {
        for (size_t i = 0; i < 7; ++i) nativeFonts[i] = wmB.face[i].empty() ? L"Segoe UI" : wmB.face[i];
    } else {
        for (size_t i = 0; i < 7; ++i) nativeFonts[i] = L"Segoe UI";
    }
    EnsureFontSubstitutesBackedUpLocked(backupPath, HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey,
                                        BuildManagedFontSubstituteKeys(nativeFonts));

    // Best-effort mirror to ProgramData so scripts\restore-native.ps1 always sees the latest backup
    MirrorBackupToSystemPathLocked(backupPath);
    return true;
}

bool NativeRegistryGuard::BackupNativeLegacyFontsIfNeeded() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    std::wstring backupPath = GetRegistryBackupPath();
    EnsureWindowMetricsBackedUpLocked(backupPath);
    std::wstring nativeFonts[7];
    LegacyWinUiMetricBackup wmB = LoadWindowMetricsBackupLocked(backupPath);
    if (wmB.valid) {
        for (size_t i = 0; i < 7; ++i) nativeFonts[i] = wmB.face[i].empty() ? L"Segoe UI" : wmB.face[i];
    } else {
        for (size_t i = 0; i < 7; ++i) nativeFonts[i] = L"Segoe UI";
    }
    EnsureFontSubstitutesBackedUpLocked(backupPath, HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey,
                                        BuildManagedFontSubstituteKeys(nativeFonts));
    MirrorBackupToSystemPathLocked(backupPath);
    return true;
}

bool NativeRegistryGuard::TryLoadBackedUpNativeWinUiFonts(
    std::wstring outNativeFonts[7],
    std::wstring* outShellDlg,
    std::wstring* outShellDlg2)
{
    const std::wstring backupPath = GetRegistryBackupPath();
    if (GetFileAttributesW(backupPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    LegacyWinUiMetricBackup wm = LoadWindowMetricsBackupLocked(backupPath);
    if (outShellDlg || outShellDlg2) {
        const auto subs = LoadFontSubstitutesBackup(backupPath);
        for (const auto& s : subs) {
            if (outShellDlg && _wcsicmp(s.keyName.c_str(), L"MS Shell Dlg") == 0 && s.existed) {
                *outShellDlg = s.origValue;
            } else if (outShellDlg2 && _wcsicmp(s.keyName.c_str(), L"MS Shell Dlg 2") == 0 && s.existed) {
                *outShellDlg2 = s.origValue;
            }
        }
    }
    if (!wm.valid) return false;
    for (size_t i = 0; i < 7; ++i) {
        outNativeFonts[i] = wm.face[i].empty() ? L"Segoe UI" : wm.face[i];
    }
    return true;
}

bool NativeRegistryGuard::TryLoadBackedUpNativeWinUiFontSizesPt(int outNativeSizesPt[7]) {
    const std::wstring backupPath = GetRegistryBackupPath();
    if (GetFileAttributesW(backupPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    LegacyWinUiMetricBackup wm = LoadWindowMetricsBackupLocked(backupPath);
    if (!wm.valid || !wm.hasHeights) return false;
    for (size_t i = 0; i < 7; ++i) {
        if (wm.height96[i] != 0) {
            const int pt = static_cast<int>((static_cast<double>(std::abs(wm.height96[i])) * 72.0 / 96.0) + 0.5);
            outNativeSizesPt[i] = (pt >= kWinUiFontSizeMinPt && pt <= kWinUiFontSizeMaxPt) ? pt : 9;
        } else {
            outNativeSizesPt[i] = 9;
        }
    }
    return true;
}

LegacySystemFontSyncResult NativeRegistryGuard::ApplyLegacySystemFontSubstitution(
    const FontSubstitutionSettings& settings,
    bool isSaeotEnabled)
{
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    const std::wstring backupPath = GetRegistryBackupPath();
    return SyncLegacySystemFontsCoreLocked(
        settings, isSaeotEnabled,
        HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey,
        backupPath, /*applyLiveSpi=*/true, nullptr);
}

LegacySystemFontSyncResult NativeRegistryGuard::ApplyLegacySystemFontSubstitutionFromDisk(bool isSaeotEnabled) {
    FontSubstitutionSettings settings{};
    LoadFontSubstitutionSettings(settings);
    return ApplyLegacySystemFontSubstitution(settings, isSaeotEnabled);
}

LegacySystemFontSyncResult NativeRegistryGuard::RestoreNativeLegacySystemFonts() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    const std::wstring backupPath = GetRegistryBackupPath();
    LegacySystemFontSyncResult res{};
    if (GetFileAttributesW(backupPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return res;
    }
    // Only restore if we have a prior backup of WindowMetrics or FontSubstitutes
    const bool hasWm  = (GetPrivateProfileIntW(L"WindowMetrics",   L"BackedUp", 0, backupPath.c_str()) != 0);
    const bool hasSub = (GetPrivateProfileIntW(L"FontSubstitutes", L"BackedUp", 0, backupPath.c_str()) != 0);
    if (!hasWm && !hasSub) {
        return res;
    }
    FontSubstitutionSettings disabled{};
    disabled.enabled = false;
    return SyncLegacySystemFontsCoreLocked(
        disabled, /*isSaeotEnabled=*/false,
        HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey,
        backupPath, /*applyLiveSpi=*/hasWm, nullptr);
}

bool NativeRegistryGuard::CheckLegacyFontSubstitutesPendingAdmin(
    const FontSubstitutionSettings& settings,
    bool isSaeotEnabled,
    std::vector<std::wstring>* outPendingKeys)
{
    if (outPendingKeys) outPendingKeys->clear();
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    const std::wstring backupPath = GetRegistryBackupPath();
    auto subBackups = LoadFontSubstitutesBackup(backupPath);
    if (subBackups.empty()) {
        std::wstring nativeFonts[7];
        QueryNativeWinUiComponentFonts(nativeFonts);
        for (const auto& k : BuildManagedFontSubstituteKeys(nativeFonts)) {
            FontSubKeyBackupEntry e{};
            e.keyName = k;
            e.existed = ReadRegSzValue(HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey, k.c_str(), e.origValue);
            subBackups.push_back(std::move(e));
        }
    }
    const auto plan = ComputeDesiredFontSubstitutesPlan(settings, isSaeotEnabled, subBackups);
    bool anyPending = false;
    for (const auto& d : plan) {
        std::wstring curVal;
        const bool curExists = ReadRegSzValue(HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey, d.keyName.c_str(), curVal);
        const bool differs = (curExists != d.shouldExist) ||
                             (curExists && d.shouldExist && _wcsicmp(curVal.c_str(), d.desiredVal.c_str()) != 0);
        if (differs) {
            anyPending = true;
            if (outPendingKeys) outPendingKeys->push_back(d.keyName);
        }
    }
    return anyPending;
}

LegacySystemFontSyncResult NativeRegistryGuard::SyncLegacyFontSubstitutesForTest(
    const FontSubstitutionSettings& settings,
    bool isSaeotEnabled,
    HKEY testRootKey,
    const wchar_t* testSubstitutesSubKey,
    const std::wstring& testBackupIniPath,
    const std::wstring nativeFontsOverride[7])
{
    return SyncLegacySystemFontsCoreLocked(
        settings, isSaeotEnabled,
        testRootKey, testSubstitutesSubKey,
        testBackupIniPath, /*applyLiveSpi=*/false, nativeFontsOverride);
}

bool NativeRegistryGuard::RepairInvalidSystemContrastIfNeeded() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    UINT liveContrast = 0;
    const bool haveSpi = (SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &liveContrast, 0) != FALSE);
    const bool spiInvalid = haveSpi && (liveContrast < kMinFontSmoothingContrast || liveContrast > kMaxFontSmoothingContrast);

    bool regInvalid = false;
    DWORD regGamma = 0;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD size = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"FontSmoothingGamma", nullptr, &type, reinterpret_cast<LPBYTE>(&regGamma), &size) == ERROR_SUCCESS) {
            if (type != REG_DWORD || size != sizeof(DWORD) ||
                regGamma < kMinFontSmoothingContrast || regGamma > kMaxFontSmoothingContrast) {
                regInvalid = true;
            }
        }
        RegCloseKey(hKey);
    }

    if (!spiInvalid && !regInvalid) {
        return false;
    }

    const DWORD safeContrast = spiInvalid
        ? (regInvalid ? kDefaultFontSmoothingContrast : SanitizeFontSmoothingContrast(regGamma))
        : SanitizeFontSmoothingContrast(static_cast<DWORD>(liveContrast));

    HKEY hWr = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_WRITE, &hWr) == ERROR_SUCCESS) {
        RegSetValueExW(hWr, L"FontSmoothingGamma", 0, REG_DWORD,
            reinterpret_cast<const BYTE*>(&safeContrast), sizeof(DWORD));
        RegCloseKey(hWr);
    }
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGCONTRAST, 0,
        reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(safeContrast)),
        SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);

    LogMessage(L"Safety", L"Repaired invalid Windows FontSmoothingGamma/contrast (spi=%u, reg=%u -> %u) for Java/JetBrains compatibility.",
        liveContrast, regGamma, safeContrast);
    return true;
}

static void CleanupLegacyExcelComAddinKeys() noexcept {
    // Clean up legacy HKCU COM Add-in keys left over from v2.11.11/v2.12.0 upgrades.
    static constexpr const wchar_t* kLegacyKeys[] = {
        L"Software\\Microsoft\\Office\\Excel\\Addins\\Saeot.ExcelFontAddin",
        L"Software\\Classes\\CLSID\\{8E4A9D3F-6B2C-4F18-9A7D-3C5E1B82F401}",
        L"Software\\Classes\\Saeot.ExcelFontAddin"
    };
    const REGSAM views[2] = { KEY_WOW64_64KEY, KEY_WOW64_32KEY };
    for (const wchar_t* subKey : kLegacyKeys) {
        for (REGSAM view : views) {
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey, 0, DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | view, &hKey) == ERROR_SUCCESS) {
                RegDeleteTreeW(hKey, nullptr);
                RegCloseKey(hKey);
            }
            RegDeleteKeyExW(HKEY_CURRENT_USER, subKey, view, 0);
        }
    }
}

bool NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode)
{
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    if (cfg.renderMode == kRenderModeWindowsNative) {
        return RestoreNativeWindowsSettings();
    }

    BackupNativeSettingsIfNeeded();
    const AvalonDisplayParams p = ComputeAvalonParamsForConfig(cfg, boostMode);
    const auto displays = EnumerateTargetAvalonDisplays();
    const std::wstring backupPath = GetRegistryBackupPath();

    // Sync HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*> so Chrome 132+ (including CIG-protected
    // renderer processes that cannot load unsigned DLLs) and all DirectWrite/WPF apps receive
    // macOS-calibrated GammaLevel, EnhancedContrastLevel, GrayscaleEnhancedContrastLevel, and ClearTypeLevel!
    for (const auto& disp : displays) {
        BackupSingleAvalonDisplay(disp, backupPath);
        std::wstring subPath = std::wstring(kAvalonRootPath) + L"\\" + disp;
        HKEY hDisp = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, subPath.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hDisp, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hDisp, L"GammaLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.gammaLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"EnhancedContrastLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.enhancedContrastLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"GrayscaleEnhancedContrastLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.grayscaleEnhancedContrastLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"ClearTypeLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.clearTypeLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"PixelStructure", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.pixelStructure), sizeof(DWORD));
            RegSetValueExW(hDisp, L"TextContrastLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.textContrastLevel), sizeof(DWORD));
            RegCloseKey(hDisp);
        }
    }

    // Apply matching Win32 SystemParametersInfo font smoothing parameters atomically
    ApplyDesktopFontSmoothingAtomically(p.enableFontSmoothing, p.fontSmoothingType, p.gammaLevel, p.fontSmoothingOrientation);
    // Activate built-in "Saeot Symbols" font (Apple Logo, Apple Keyboard, Nintendo Buttons, Linux Tux)
    ActivateSaeotSymbolsFont();
    CleanupLegacyExcelComAddinKeys();
    return true;
}

bool NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing() {
    SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
    SaeotGeneralSettings gen{};
    LoadConfigFromIni(GetDefaultConfigPath(), cfg, nullptr, &gen);
    return ApplyMacOSFriendlyDesktopSmoothing(cfg, gen.chromiumBoostMode);
}

bool NativeRegistryGuard::SyncAvalonDisplaysForTopologyChange(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode)
{
    if (cfg.renderMode == kRenderModeWindowsNative || cfg.forceDisableClearType == 0) {
        return false;
    }
    ScopedNamedMutex lock(kMutexRegistryGuardName, 3000);
    const AvalonDisplayParams p = ComputeAvalonParamsForConfig(cfg, boostMode);
    const auto displays = EnumerateTargetAvalonDisplays();
    const std::wstring backupPath = GetRegistryBackupPath();

    for (const auto& disp : displays) {
        BackupSingleAvalonDisplay(disp, backupPath);
        std::wstring subPath = std::wstring(kAvalonRootPath) + L"\\" + disp;
        HKEY hDisp = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, subPath.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hDisp, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hDisp, L"GammaLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.gammaLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"EnhancedContrastLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.enhancedContrastLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"GrayscaleEnhancedContrastLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.grayscaleEnhancedContrastLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"ClearTypeLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.clearTypeLevel), sizeof(DWORD));
            RegSetValueExW(hDisp, L"PixelStructure", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.pixelStructure), sizeof(DWORD));
            RegSetValueExW(hDisp, L"TextContrastLevel", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&p.textContrastLevel), sizeof(DWORD));
            RegCloseKey(hDisp);
        }
    }
    MirrorBackupToSystemPathLocked(backupPath);
    return true;
}

bool NativeRegistryGuard::RestoreNativeWindowsSettings() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);
    std::wstring backupPath = GetRegistryBackupPath();

    DWORD smoothingType = 2; // Windows 11 native ClearType
    DWORD smoothingGamma = 1200;
    DWORD smoothingOrient = 1;
    wchar_t smoothing[16] = L"2";

    if (GetFileAttributesW(backupPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        GetPrivateProfileStringW(L"Desktop", L"FontSmoothing", L"2", smoothing, 16, backupPath.c_str());
        smoothingType   = SanitizeFontSmoothingType(GetPrivateProfileIntW(L"Desktop", L"FontSmoothingType", 2, backupPath.c_str()));
        smoothingGamma  = SanitizeFontSmoothingContrast(GetPrivateProfileIntW(L"Desktop", L"FontSmoothingGamma", kDefaultFontSmoothingContrast, backupPath.c_str()));
        smoothingOrient = SanitizeFontSmoothingOrientation(GetPrivateProfileIntW(L"Desktop", L"FontSmoothingOrientation", 1, backupPath.c_str()));

        // Restore exact backed-up Avalon.Graphics display subkeys/values (supports dual/triple/quad/N displays)
        std::wstring dispList(4096u, L'\0');
        DWORD dispGot = GetPrivateProfileStringW(L"Avalon", L"Displays", L"", dispList.data(),
            static_cast<DWORD>(dispList.size()), backupPath.c_str());
        dispList.resize(dispGot);
        size_t pos = 0;
        while (pos < dispList.size()) {
            size_t comma = dispList.find(L',', pos);
            std::wstring disp = (comma == std::wstring::npos) ? dispList.substr(pos) : dispList.substr(pos, comma - pos);
            pos = (comma == std::wstring::npos) ? dispList.size() : (comma + 1);
            if (disp.empty()) continue;

            std::wstring sec = L"Avalon_" + disp;
            if (GetPrivateProfileIntW(sec.c_str(), L"BackedUp", 0, backupPath.c_str()) == 0) continue;
            bool existed = (GetPrivateProfileIntW(sec.c_str(), L"Existed", 0, backupPath.c_str()) != 0);
            std::wstring subPath = std::wstring(kAvalonRootPath) + L"\\" + disp;

            HKEY hDisp = nullptr;
            if (existed) {
                if (RegCreateKeyExW(HKEY_CURRENT_USER, subPath.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hDisp, nullptr) == ERROR_SUCCESS) {
                    for (const wchar_t* valName : kAvalonValueNames) {
                        std::wstring hasKey = std::wstring(L"Has_") + valName;
                        bool hadVal = (GetPrivateProfileIntW(sec.c_str(), hasKey.c_str(), 0, backupPath.c_str()) != 0);
                        if (hadVal) {
                            DWORD origVal = GetPrivateProfileIntW(sec.c_str(), valName, 0, backupPath.c_str());
                            RegSetValueExW(hDisp, valName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&origVal), sizeof(DWORD));
                        } else {
                            RegDeleteValueW(hDisp, valName);
                        }
                    }
                    RegCloseKey(hDisp);
                }
            } else {
                if (RegOpenKeyExW(HKEY_CURRENT_USER, subPath.c_str(), 0, KEY_READ | KEY_WRITE, &hDisp) == ERROR_SUCCESS) {
                    for (const wchar_t* valName : kAvalonValueNames) {
                        RegDeleteValueW(hDisp, valName);
                    }
                    DWORD valCount = 0, subCount = 0;
                    bool isEmpty = (RegQueryInfoKeyW(hDisp, nullptr, nullptr, nullptr, &subCount, nullptr, nullptr, &valCount, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS &&
                                    valCount == 0 && subCount == 0);
                    RegCloseKey(hDisp);
                    if (isEmpty) {
                        RegDeleteKeyW(HKEY_CURRENT_USER, subPath.c_str());
                    }
                }
            }
        }
    }

    smoothingType   = SanitizeFontSmoothingType(smoothingType);
    smoothingGamma  = SanitizeFontSmoothingContrast(smoothingGamma);
    smoothingOrient = SanitizeFontSmoothingOrientation(smoothingOrient);

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"FontSmoothing", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(smoothing), static_cast<DWORD>((wcslen(smoothing) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hKey, L"FontSmoothingType", 0, REG_DWORD,
            reinterpret_cast<const BYTE*>(&smoothingType), sizeof(DWORD));
        RegSetValueExW(hKey, L"FontSmoothingGamma", 0, REG_DWORD,
            reinterpret_cast<const BYTE*>(&smoothingGamma), sizeof(DWORD));
        RegSetValueExW(hKey, L"FontSmoothingOrientation", 0, REG_DWORD,
            reinterpret_cast<const BYTE*>(&smoothingOrient), sizeof(DWORD));
        RegCloseKey(hKey);
    }

    BOOL enableSmooth = (smoothing[0] != L'0');
    ApplyDesktopFontSmoothingAtomically(enableSmooth, smoothingType, smoothingGamma, smoothingOrient);
    // Cleanly restore backed-up Windows WindowMetrics & HKLM FontSubstitutes when saeot is deactivated/restored
    {
        const bool hasWm  = (GetPrivateProfileIntW(L"WindowMetrics",   L"BackedUp", 0, backupPath.c_str()) != 0);
        const bool hasSub = (GetPrivateProfileIntW(L"FontSubstitutes", L"BackedUp", 0, backupPath.c_str()) != 0);
        if (hasWm || hasSub) {
            FontSubstitutionSettings disabled{};
            disabled.enabled = false;
            auto legacyRes = SyncLegacySystemFontsCoreLocked(
                disabled, /*isSaeotEnabled=*/false,
                HKEY_LOCAL_MACHINE, kFontSubstitutesSubKey,
                backupPath, /*applyLiveSpi=*/hasWm, nullptr);
            if (legacyRes.rebootRequired) {
                std::wstring joined;
                for (const auto& a : legacyRes.changedAreas) {
                    if (!joined.empty()) joined += L" · ";
                    joined += a;
                }
                MarkLegacyRebootPendingForCurrentBoot(joined, /*restoredToNative=*/true);
            }
        }
    }
    // Cleanly remove "Saeot Symbols" registration & FontLink entries when saeot is deactivated/restored
    DeactivateSaeotSymbolsFont();
    CleanupLegacyExcelComAddinKeys();
    return true;
}

bool GrantAppContainerReadExecuteAcl(const std::wstring& filePath) {
    // Grant Read & Execute to:
    //  - S-1-15-2-1: ALL APPLICATION PACKAGES (UWP / WinUI 3 / AppContainer)
    //  - S-1-15-2-2: ALL RESTRICTED APPLICATION PACKAGES (Chrome / Edge / WebView2 LPAC sandbox)
    //  - S-1-5-19:   NT AUTHORITY\LOCAL SERVICE (Windows FontCache service for GetSystemFontCollection)
    //  - S-1-1-0:    Everyone (Firefox Content Sandbox Level 9 Restricted Token & all desktop users)
    static constexpr const wchar_t* kReadSids[] = {
        L"S-1-15-2-1",
        L"S-1-15-2-2",
        L"S-1-5-19",
        L"S-1-1-0"
    };
    PSID sids[4]{};
    ULONG count = 0;
    for (const wchar_t* sidStr : kReadSids) {
        PSID s = nullptr;
        if (ConvertStringSidToSidW(sidStr, &s) && s) {
            sids[count++] = s;
        }
    }
    if (count == 0) {
        return false;
    }

    PACL oldDacl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    DWORD res = GetNamedSecurityInfoW(
        filePath.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &oldDacl, nullptr, &sd);

    const DWORD attr = GetFileAttributesW(filePath.c_str());
    const bool isDir = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
    const DWORD inheritFlags = isDir ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) : NO_INHERITANCE;

    bool ok = false;
    if (res == ERROR_SUCCESS) {
        EXPLICIT_ACCESSW eas[4]{};
        for (ULONG i = 0; i < count; ++i) {
            eas[i].grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
            eas[i].grfAccessMode        = GRANT_ACCESS;
            eas[i].grfInheritance       = inheritFlags;
            eas[i].Trustee.TrusteeForm  = TRUSTEE_IS_SID;
            eas[i].Trustee.TrusteeType  = TRUSTEE_IS_WELL_KNOWN_GROUP;
            eas[i].Trustee.ptstrName    = static_cast<LPWSTR>(sids[i]);
        }

        PACL newDacl = nullptr;
        if (SetEntriesInAclW(count, eas, oldDacl, &newDacl) == ERROR_SUCCESS) {
            if (SetNamedSecurityInfoW(
                    const_cast<LPWSTR>(filePath.c_str()),
                    SE_FILE_OBJECT,
                    DACL_SECURITY_INFORMATION,
                    nullptr, nullptr, newDacl, nullptr) == ERROR_SUCCESS) {
                ok = true;
            }
            LocalFree(newDacl);
        }
        LocalFree(sd);
    }

    for (ULONG i = 0; i < count; ++i) {
        LocalFree(sids[i]);
    }
    return ok;
}

static void GrantUsersModifyOnDirBestEffort(const std::wstring& dirPath) {
    PSID usersSid = nullptr;
    if (!ConvertStringSidToSidW(L"S-1-5-32-545", &usersSid) || !usersSid) {
        return;
    }
    PACL oldDacl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (GetNamedSecurityInfoW(dirPath.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
            nullptr, nullptr, &oldDacl, nullptr, &sd) == ERROR_SUCCESS) {
        EXPLICIT_ACCESSW ea{};
        ea.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE;
        ea.grfAccessMode        = GRANT_ACCESS;
        ea.grfInheritance       = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
        ea.Trustee.TrusteeForm  = TRUSTEE_IS_SID;
        ea.Trustee.TrusteeType  = TRUSTEE_IS_WELL_KNOWN_GROUP;
        ea.Trustee.ptstrName    = static_cast<LPWSTR>(usersSid);
        PACL newDacl = nullptr;
        if (SetEntriesInAclW(1, &ea, oldDacl, &newDacl) == ERROR_SUCCESS) {
            SetNamedSecurityInfoW(const_cast<LPWSTR>(dirPath.c_str()), SE_FILE_OBJECT,
                DACL_SECURITY_INFORMATION, nullptr, nullptr, newDacl, nullptr);
            LocalFree(newDacl);
        }
        LocalFree(sd);
    }
    LocalFree(usersSid);
}

void EnsureSaeotDataDirectoryAcls() {
    const std::wstring root = GetSaeotDataDir();
    if (root.empty()) return;
    CreateDirectoryW(root.c_str(), nullptr);
    GrantAppContainerReadExecuteAcl(root);
    if (IsCurrentProcessElevated()) {
        GrantUsersModifyOnDirBestEffort(root);
    }
    static constexpr const wchar_t* kSubDirs[] = {
        L"\\fonts",
        L"\\sym_fonts",
        L"\\unhint_cache",
        L"\\ebdt_cache",
        L"\\logs"
    };
    for (const wchar_t* sub : kSubDirs) {
        const std::wstring full = root + sub;
        CreateDirectoryW(full.c_str(), nullptr);
        GrantAppContainerReadExecuteAcl(full);
        if (IsCurrentProcessElevated()) {
            GrantUsersModifyOnDirBestEffort(full);
        }
    }
}

std::wstring NormalizeDirectoryPathW(const std::wstring& path) {
    if (path.empty()) return {};
    wchar_t full[MAX_PATH * 2]{};
    DWORD n = GetFullPathNameW(path.c_str(), _countof(full), full, nullptr);
    std::wstring res = (n > 0 && n < _countof(full)) ? std::wstring(full, n) : path;
    while (res.size() > 3 && (res.back() == L'\\' || res.back() == L'/')) {
        res.pop_back();
    }
    return res;
}

std::wstring GetDefaultOfficialInstallDir() {
    wchar_t pf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"ProgramFiles", pf, _countof(pf));
    if (len > 0 && len < _countof(pf)) {
        return NormalizeDirectoryPathW(std::wstring(pf) + L"\\saeot");
    }
    return L"C:\\Program Files\\saeot";
}

SaeotInstallStatus QuerySaeotInstallStatus(DWORD servicePid) {
    SaeotInstallStatus st{};
    st.currentExecDir = NormalizeDirectoryPathW(GetExecutableDirectory());

    auto readRegKey = [&](REGSAM viewFlag) -> bool {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot", 0, KEY_READ | viewFlag, &hKey) != ERROR_SUCCESS) {
            return false;
        }
        wchar_t dirBuf[MAX_PATH * 2]{};
        DWORD dirSz = sizeof(dirBuf);
        DWORD type = 0;
        bool hasDir = (RegQueryValueExW(hKey, L"InstallDir", nullptr, &type,
            reinterpret_cast<LPBYTE>(dirBuf), &dirSz) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && dirBuf[0] != L'\0');

        wchar_t verBuf[64]{};
        DWORD verSz = sizeof(verBuf);
        if (RegQueryValueExW(hKey, L"Version", nullptr, &type,
            reinterpret_cast<LPBYTE>(verBuf), &verSz) == ERROR_SUCCESS && type == REG_SZ) {
            st.registeredVersion = verBuf;
        }
        RegCloseKey(hKey);

        if (hasDir) {
            st.registeredInstallDir = NormalizeDirectoryPathW(dirBuf);
            DWORD attr = GetFileAttributesW(st.registeredInstallDir.c_str());
            st.hasOfficialInstallRecord = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
            return st.hasOfficialInstallRecord;
        }
        return false;
    };

    if (!readRegKey(KEY_WOW64_64KEY)) {
        readRegKey(0);
    }

    if (st.hasOfficialInstallRecord) {
        st.runningFromInstalledPath = (_wcsicmp(st.currentExecDir.c_str(), st.registeredInstallDir.c_str()) == 0);
    }

    if (servicePid > 0) {
        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, servicePid);
        if (hProc) {
            wchar_t imgBuf[MAX_PATH * 2]{};
            DWORD sz = _countof(imgBuf);
            if (QueryFullProcessImageNameW(hProc, 0, imgBuf, &sz) && sz > 0) {
                std::wstring full(imgBuf, sz);
                size_t sl = full.find_last_of(L"\\/");
                if (sl != std::wstring::npos) {
                    st.serviceExecDir = NormalizeDirectoryPathW(full.substr(0, sl));
                    if (st.hasOfficialInstallRecord) {
                        st.serviceFromInstalledPath = (_wcsicmp(st.serviceExecDir.c_str(), st.registeredInstallDir.c_str()) == 0);
                    } else {
                        st.serviceFromInstalledPath = false;
                    }
                }
            }
            CloseHandle(hProc);
        }
    }
    return st;
}

static bool IsOfficeMainFrameWindowClassForRefresh(const wchar_t* cls) noexcept {
    if (!cls || !cls[0]) return false;
    static const wchar_t* kOfficeFrames[] = {
        L"XLMAIN",
        L"OpusApp",
        L"PPTFrameClass",
        L"rctrl_renwnd32",
        L"Framework::CFrame",
        L"OMain",
        L"MSWinPub",
        L"VISIOA",
        L"JWinProjMainClass"
    };
    for (const wchar_t* f : kOfficeFrames) {
        if (_wcsicmp(cls, f) == 0) return true;
    }
    return false;
}

static BOOL CALLBACK FlushOfficeChildWindowProc(HWND child, LPARAM) {
    if (IsWindowVisible(child)) {
        PostMessageW(child, WM_THEMECHANGED, 0, 0);
        PostMessageW(child, WM_SYSCOLORCHANGE, 0, 0);
    }
    return TRUE;
}

static BOOL CALLBACK InvalidateTopWindowProc(HWND hwnd, LPARAM) {
    if (IsWindowVisible(hwnd)) {
        // Office apps (Excel/Word/PowerPoint/Outlook) ignore plain WM_SETTINGCHANGE/RedrawWindow
        // on cached NetUI Ribbon & Grid offscreen bitmaps; posting WM_THEMECHANGED + WM_SYSCOLORCHANGE
        // forces an immediate full-window repaint on live toggle / preset / font-sub changes!
        wchar_t cls[64]{};
        if (GetClassNameW(hwnd, cls, _countof(cls)) > 0 && IsOfficeMainFrameWindowClassForRefresh(cls)) {
            PostMessageW(hwnd, WM_THEMECHANGED, 0, 0);
            PostMessageW(hwnd, WM_SYSCOLORCHANGE, 0, 0);
            EnumChildWindows(hwnd, FlushOfficeChildWindowProc, 0);
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            return TRUE;
        }
        // Async invalidation (NO RDW_UPDATENOW!) prevents multi-second desktop stalls on toggle/preset change
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
    return TRUE;
}

struct SharedBroadcastStamp {
    uint64_t lastTick;
    uint64_t lastStateSig;
};

static uint64_t ComputeCurrentBroadcastStateSig() noexcept {
    SharedControlHandle sh;
    if (!sh.OpenExisting(true) || !sh.IsValid()) {
        return 0ULL;
    }
    const auto* s = sh.Get();
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(static_cast<uint64_t>(s->enabled));
    mix(static_cast<uint64_t>(s->emergencyKill));
    mix(static_cast<uint64_t>(s->generation));
    mix(static_cast<uint64_t>(s->displayEpoch));
    mix(static_cast<uint64_t>(s->chromiumBoostMode));
    mix(static_cast<uint64_t>(s->config.renderMode));
    mix(static_cast<uint64_t>(s->config.preset));
    mix(static_cast<uint64_t>(s->config.ignoreEmbeddedBitmaps));
    return (h == 0ULL) ? 1ULL : h;
}

static HANDLE GetCachedBroadcastStampMap() {
    static std::atomic<HANDLE> s_cached{ nullptr };
    HANDLE existing = s_cached.load(std::memory_order_acquire);
    if (existing) return existing;

    static constexpr const wchar_t* kStampName = L"Local\\SaeotBroadcastStamp";
    static constexpr const wchar_t* kSddls[] = {
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x000F001F;;;AU)S:(ML;;NW;;;ME)",
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x000F001F;;;AU)"
    };
    HANDLE created = nullptr;
    for (const wchar_t* sddl : kSddls) {
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr) && sd) {
            SECURITY_ATTRIBUTES sa{};
            sa.nLength              = sizeof(sa);
            sa.lpSecurityDescriptor = sd;
            sa.bInheritHandle       = FALSE;
            created = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(SharedBroadcastStamp), kStampName);
            DWORD err = GetLastError();
            LocalFree(sd);
            if (created) break;
            if (err == ERROR_ACCESS_DENIED) {
                created = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, kStampName);
                if (created) break;
            }
        }
    }
    if (!created) {
        created = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(SharedBroadcastStamp), kStampName);
        if (!created && GetLastError() == ERROR_ACCESS_DENIED) {
            created = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, kStampName);
        }
    }
    if (!created) return nullptr;

    HANDLE expected = nullptr;
    if (!s_cached.compare_exchange_strong(expected, created, std::memory_order_acq_rel)) {
        CloseHandle(created);
        return expected;
    }
    return created;
}

void BroadcastSystemFontRefresh() {
    ScopedNamedMutex lock(kMutexBroadcastName, 2500);

    const uint64_t stateSig = ComputeCurrentBroadcastStateSig();
    const uint64_t nowTick  = GetTickCount64();

    // Coalesce duplicate broadcasts for the exact same rendering state across processes (e.g.
    // saeot_tray + saeot_svc reacting to the same toggle, or rapid CLI spam of identical commands)
    // while ALWAYS immediately broadcasting whenever the state signature actually changed!
    HANDLE hStamp = GetCachedBroadcastStampMap();
    SharedBroadcastStamp* stamp = hStamp
        ? static_cast<SharedBroadcastStamp*>(MapViewOfFile(hStamp, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedBroadcastStamp)))
        : nullptr;
    if (stamp && stateSig != 0ULL &&
        stamp->lastStateSig == stateSig &&
        nowTick >= stamp->lastTick &&
        (nowTick - stamp->lastTick) < 350ULL) {
        UnmapViewOfFile(stamp);
        return;
    }

    DWORD_PTR result = 0;
    // Notify Win32, DirectWrite, Firefox (nsLookAndFeel), Edge, and Chrome SingletonHwnd listeners
    // of WindowMetrics (NONCLIENTMETRICS), font smoothing, and Avalon.Graphics contrast/gamma updates.
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS,
        reinterpret_cast<LPARAM>(L"WindowMetrics"), SMTO_ABORTIFHUNG | SMTO_NORMAL, 150, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING,
        reinterpret_cast<LPARAM>(L"WindowMetrics"), SMTO_ABORTIFHUNG | SMTO_NORMAL, 150, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE,
        0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 100, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGCONTRAST,
        0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 100, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGORIENTATION,
        0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 100, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
        0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 100, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_FONTCHANGE, 0, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 150, &result);
    EnumWindows(InvalidateTopWindowProc, 0);

    if (stamp) {
        stamp->lastTick     = GetTickCount64();
        stamp->lastStateSig = stateSig;
        UnmapViewOfFile(stamp);
    }
}

bool IsCorruptedOfficeFontBitmapCacheBytes(const uint8_t* data, size_t size) noexcept {
    // Office Font Bitmap Cache (fbc*.tmp) v4 layout:
    //   32-byte header: [0]=version(4), [4]=entryCount, [5]=lcid, [7]=bitmapHeight (e.g. 30)
    //   Followed by entryCount x 84-byte records where offsets +60,+64,+68,+72 hold (width, height, bitOffset, bitSize)
    //   Followed by 1bpp monochrome bitmap payloads (1=white background 0xFF, 0=black text ink 0x00).
    // Healthy text previews are ~80-95% white (0xFF); pre-fix 32bpp->1bpp BitBlt poisoned entries are ~92-96% 0x00!
    if (!data || size < 32u + 84u) return false;

    auto readU32 = [&](size_t off) noexcept -> uint32_t {
        uint32_t v = 0;
        std::memcpy(&v, data + off, sizeof(v));
        return v;
    };

    const uint32_t version = readU32(0u);
    const uint32_t count   = readU32(16u);
    const uint32_t bmpH    = readU32(28u);
    if (version != 4u || count == 0u || count > 8192u || bmpH < 8u || bmpH > 256u) {
        return false;
    }

    const uint64_t tableEnd = 32ULL + static_cast<uint64_t>(count) * 84ULL;
    if (tableEnd >= size) return false;

    for (uint32_t i = 0; i < count; ++i) {
        const size_t eOff = 32u + static_cast<size_t>(i) * 84u;
        const uint32_t w    = readU32(eOff + 60u);
        const uint32_t h    = readU32(eOff + 64u);
        const uint32_t boff = readU32(eOff + 68u);
        const uint32_t bsz  = readU32(eOff + 72u);
        if (w < 64u || h < 8u || bsz < 100u || boff < tableEnd ||
            static_cast<uint64_t>(boff) + static_cast<uint64_t>(bsz) > size) {
            continue;
        }
        size_t zeroBytes = 0u;
        const uint8_t* p = data + boff;
        for (uint32_t k = 0; k < bsz; ++k) {
            if (p[k] == 0x00u) ++zeroBytes;
        }
        if (zeroBytes * 100u >= static_cast<size_t>(bsz) * 85u) {
            return true;
        }
    }
    return false;
}

uint32_t PurgeCorruptedOfficeFontBitmapCaches(const std::wstring* explicitDir) noexcept {
    try {
        std::wstring dir;
        if (explicitDir && !explicitDir->empty()) {
            dir = *explicitDir;
        } else {
            wchar_t appData[MAX_PATH * 2]{};
            DWORD len = GetEnvironmentVariableW(L"APPDATA", appData, _countof(appData));
            if (len == 0 || len >= _countof(appData)) return 0u;
            dir.assign(appData, len);
            dir += L"\\Microsoft\\Office";
        }
        while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) {
            dir.pop_back();
        }
        if (dir.empty()) return 0u;

        std::wstring pattern = dir + L"\\fbc*.tmp";
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return 0u;

        uint32_t purged = 0u;
        std::vector<uint8_t> buf;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
            const uint64_t fSize = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            if (fSize < 32ULL + 84ULL || fSize > 16ULL * 1024ULL * 1024ULL) continue;

            std::wstring fullPath = dir + L"\\" + fd.cFileName;
            HANDLE hFile = CreateFileW(
                fullPath.c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hFile == INVALID_HANDLE_VALUE) continue;

            buf.resize(static_cast<size_t>(fSize));
            DWORD rd = 0;
            const bool readOk = ReadFile(hFile, buf.data(), static_cast<DWORD>(fSize), &rd, nullptr) &&
                                (rd == static_cast<DWORD>(fSize));
            CloseHandle(hFile);

            if (readOk && IsCorruptedOfficeFontBitmapCacheBytes(buf.data(), buf.size())) {
                if (DeleteFileW(fullPath.c_str())) {
                    ++purged;
                }
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
        return purged;
    } catch (...) {
        return 0u;
    }
}

bool ShouldBypassOfficeFontBitmapCacheFromStack(
    const void* const* frameModules,
    size_t count,
    const void* mso98Mod,
    const void* mso40Mod) noexcept
{
    if (!frameModules || count < 2u || !mso98Mod || !mso40Mod || mso98Mod == mso40Mod) {
        return false;
    }
    // The Office Font Dropdown cache check always calls GetSystemMetrics(SM_REMOTESESSION)
    // from mso98win32client.dll (frame 0 on x64 tail-jump via mso20, or frames 1..3 on x86/non-tail-call),
    // invoked by mso40uiwin32client.dll's NetUI dropdown paint pipeline in an outer frame.
    // Unrelated mso98win32client.dll tooltip animations do NOT have mso40uiwin32client.dll as an outer caller.
    bool sawMso98Inner = false;
    for (size_t i = 0; i < count; ++i) {
        const void* mod = frameModules[i];
        if (!mod) continue;
        if (!sawMso98Inner) {
            if (i < 4u && mod == mso98Mod) {
                sawMso98Inner = true;
            }
        } else if (mod == mso40Mod) {
            return true;
        }
    }
    return false;
}

void ApplyOfficeSubFontTextMetricsParity(
    BYTE& tmCharSet,
    BYTE& tmPitchAndFamily,
    BYTE origCharSet,
    BYTE origPitchAndFamily) noexcept
{
    if (origCharSet != DEFAULT_CHARSET &&
        origCharSet != SYMBOL_CHARSET &&
        origCharSet != OEM_CHARSET) {
        tmCharSet = origCharSet;
    }
    const BYTE origFamily = static_cast<BYTE>(origPitchAndFamily & 0xF0u);
    if (origFamily != 0u) {
        tmPitchAndFamily = static_cast<BYTE>((tmPitchAndFamily & 0x0Fu) | origFamily);
    }
}

void LogMessage(const wchar_t* component, const wchar_t* fmt, ...) {
    std::wstring logDir = GetSaeotDataDir() + L"\\logs";
    CreateDirectoryW(logDir.c_str(), nullptr);
    std::wstring logPath = logDir + L"\\saeot.log";

    SYSTEMTIME st{};
    GetLocalTime(&st);

    wchar_t msg[1024] = {};
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(msg, _countof(msg), _TRUNCATE, fmt, args);
    va_end(args);

    FILE* fp = nullptr;
    if (_wfopen_s(&fp, logPath.c_str(), L"a, ccs=UTF-8") == 0 && fp) {
        fwprintf(fp, L"[%04u-%02u-%02u %02u:%02u:%02u.%03u][PID:%lu][%s] %s\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
            GetCurrentProcessId(), component ? component : L"Core", msg);
        fclose(fp);
    }
}

} // namespace saeot
