#include "saeot_safety.h"
#include "saeot_config.h"
#include "saeot_symbols_font.h"
#include <aclapi.h>
#include <sddl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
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
static constexpr const wchar_t* kAvalonValueNames[] = {
    L"GammaLevel",
    L"EnhancedContrastLevel",
    L"GrayscaleEnhancedContrastLevel",
    L"ClearTypeLevel",
    L"PixelStructure",
    L"TextContrastLevel"
};

static std::vector<std::wstring> EnumerateTargetAvalonDisplays() {
    std::set<std::wstring> names;

    // 1. Active Windows display devices (e.g. \\.\DISPLAY1 -> DISPLAY1)
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    for (DWORD idx = 0; idx < 16 && EnumDisplayDevicesW(nullptr, idx, &dd, 0); ++idx) {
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

    // 2. Any pre-existing Avalon.Graphics display subkeys (e.g. DISPLAY1, DISPLAY2)
    HKEY hAvalon = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kAvalonRootPath, 0, KEY_READ, &hAvalon) == ERROR_SUCCESS) {
        wchar_t subName[128]{};
        for (DWORD idx = 0; idx < 32; ++idx) {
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

    // Track display list in [Avalon] Displays=...
    wchar_t existingList[1024]{};
    GetPrivateProfileStringW(L"Avalon", L"Displays", L"", existingList, _countof(existingList), backupPath.c_str());
    std::wstring listStr(existingList);
    if (listStr.find(display) == std::wstring::npos) {
        if (!listStr.empty()) listStr += L",";
        listStr += display;
        WritePrivateProfileStringW(L"Avalon", L"Displays", listStr.c_str(), backupPath.c_str());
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

    // Best-effort mirror to ProgramData so scripts\restore-native.ps1 always sees the latest backup
    std::wstring sysPath = GetSystemRegistryBackupPath();
    if (_wcsicmp(backupPath.c_str(), sysPath.c_str()) != 0) {
        CopyFileW(backupPath.c_str(), sysPath.c_str(), FALSE);
    }
    return true;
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
    return true;
}

bool NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing() {
    SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
    SaeotGeneralSettings gen{};
    LoadConfigFromIni(GetDefaultConfigPath(), cfg, nullptr, &gen);
    return ApplyMacOSFriendlyDesktopSmoothing(cfg, gen.chromiumBoostMode);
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

        // Restore exact backed-up Avalon.Graphics display subkeys/values
        wchar_t dispListBuf[1024]{};
        GetPrivateProfileStringW(L"Avalon", L"Displays", L"", dispListBuf, _countof(dispListBuf), backupPath.c_str());
        std::wstring dispList(dispListBuf);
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
    // Cleanly remove "Saeot Symbols" registration & FontLink entries when saeot is deactivated/restored
    DeactivateSaeotSymbolsFont();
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

static BOOL CALLBACK InvalidateTopWindowProc(HWND hwnd, LPARAM) {
    if (IsWindowVisible(hwnd)) {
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
    // Notify Win32, DirectWrite, Edge, and Chrome SingletonHwnd listeners of font smoothing
    // type, orientation, and Avalon.Graphics contrast/gamma updates even when only contrast sliders changed.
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
