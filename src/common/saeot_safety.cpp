#include "saeot_safety.h"
#include "saeot_config.h"
#include <aclapi.h>
#include <sddl.h>
#include <cstdarg>
#include <cstdio>

namespace saeot {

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
    WritePrivateProfileStringW(L"Watchdog", L"UncleanActive", L"0", m_statePath.c_str());
    WritePrivateProfileStringW(L"Watchdog", L"RecentCrashCount", L"0", m_statePath.c_str());
}

void StartupWatchdog::Reset() {
    RecordCleanShutdown();
}

static std::wstring GetRegistryBackupPath() {
    return GetSaeotDataDir() + L"\\native_registry_backup.ini";
}

bool NativeRegistryGuard::BackupNativeSettingsIfNeeded() {
    std::wstring backupPath = GetRegistryBackupPath();
    if (GetFileAttributesW(backupPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return true; // Already backed up! Never overwrite original native backup.
    }

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }

    wchar_t smoothing[16] = L"2";
    DWORD size = sizeof(smoothing);
    RegQueryValueExW(hKey, L"FontSmoothing", nullptr, nullptr, reinterpret_cast<LPBYTE>(smoothing), &size);

    DWORD smoothingType = 2; // ClearType default on Windows 11
    size = sizeof(DWORD);
    RegQueryValueExW(hKey, L"FontSmoothingType", nullptr, nullptr, reinterpret_cast<LPBYTE>(&smoothingType), &size);

    DWORD smoothingGamma = 1200;
    size = sizeof(DWORD);
    RegQueryValueExW(hKey, L"FontSmoothingGamma", nullptr, nullptr, reinterpret_cast<LPBYTE>(&smoothingGamma), &size);

    DWORD smoothingOrient = 1;
    size = sizeof(DWORD);
    RegQueryValueExW(hKey, L"FontSmoothingOrientation", nullptr, nullptr, reinterpret_cast<LPBYTE>(&smoothingOrient), &size);

    RegCloseKey(hKey);

    WritePrivateProfileStringW(L"Desktop", L"FontSmoothing", smoothing, backupPath.c_str());
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%u", smoothingType);
    WritePrivateProfileStringW(L"Desktop", L"FontSmoothingType", buf, backupPath.c_str());
    swprintf_s(buf, L"%u", smoothingGamma);
    WritePrivateProfileStringW(L"Desktop", L"FontSmoothingGamma", buf, backupPath.c_str());
    swprintf_s(buf, L"%u", smoothingOrient);
    WritePrivateProfileStringW(L"Desktop", L"FontSmoothingOrientation", buf, backupPath.c_str());
    return true;
}

bool NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing() {
    BackupNativeSettingsIfNeeded();
    // Switch Windows' built-in SPI_SETFONTSMOOTHINGTYPE from ClearType (2) to Standard Grayscale (1)
    // so even non-hooked/PPL windows avoid RGB ClearType fringing while Saeot handles hooked apps.
    SystemParametersInfoW(SPI_SETFONTSMOOTHING, TRUE, nullptr, SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(FE_FONTSMOOTHINGSTANDARD)), SPIF_SENDCHANGE);
    return true;
}

bool NativeRegistryGuard::RestoreNativeWindowsSettings() {
    std::wstring backupPath = GetRegistryBackupPath();

    DWORD smoothingType = 2; // Windows 11 native ClearType
    DWORD smoothingGamma = 1200;
    DWORD smoothingOrient = 1;
    wchar_t smoothing[16] = L"2";

    if (GetFileAttributesW(backupPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        GetPrivateProfileStringW(L"Desktop", L"FontSmoothing", L"2", smoothing, 16, backupPath.c_str());
        smoothingType   = GetPrivateProfileIntW(L"Desktop", L"FontSmoothingType", 2, backupPath.c_str());
        smoothingGamma  = GetPrivateProfileIntW(L"Desktop", L"FontSmoothingGamma", 1200, backupPath.c_str());
        smoothingOrient = GetPrivateProfileIntW(L"Desktop", L"FontSmoothingOrientation", 1, backupPath.c_str());
    }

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
    SystemParametersInfoW(SPI_SETFONTSMOOTHING, enableSmooth, nullptr, SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(smoothingType)), SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGCONTRAST, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(smoothingGamma)), SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETFONTSMOOTHINGORIENTATION, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(smoothingOrient)), SPIF_SENDCHANGE);
    return true;
}

bool GrantAppContainerReadExecuteAcl(const std::wstring& filePath) {
    PSID appPackagesSid = nullptr;
    if (!ConvertStringSidToSidW(L"S-1-15-2-1", &appPackagesSid)) {
        return false;
    }

    PACL oldDacl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    DWORD res = GetNamedSecurityInfoW(
        filePath.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &oldDacl, nullptr, &sd);

    bool ok = false;
    if (res == ERROR_SUCCESS) {
        EXPLICIT_ACCESSW ea{};
        ea.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
        ea.grfAccessMode        = GRANT_ACCESS;
        ea.grfInheritance       = NO_INHERITANCE;
        ea.Trustee.TrusteeForm  = TRUSTEE_IS_SID;
        ea.Trustee.TrusteeType  = TRUSTEE_IS_WELL_KNOWN_GROUP;
        ea.Trustee.ptstrName    = static_cast<LPWSTR>(appPackagesSid);

        PACL newDacl = nullptr;
        if (SetEntriesInAclW(1, &ea, oldDacl, &newDacl) == ERROR_SUCCESS) {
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

    LocalFree(appPackagesSid);
    return ok;
}

static BOOL CALLBACK InvalidateTopWindowProc(HWND hwnd, LPARAM) {
    if (IsWindowVisible(hwnd)) {
        // Async invalidation (NO RDW_UPDATENOW!) prevents multi-second desktop stalls on toggle/preset change
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
    return TRUE;
}

void BroadcastSystemFontRefresh() {
    DWORD_PTR result = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING,
        reinterpret_cast<LPARAM>(L"WindowMetrics"), SMTO_ABORTIFHUNG | SMTO_NORMAL, 200, &result);
    SendMessageTimeoutW(HWND_BROADCAST, WM_FONTCHANGE, 0, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 200, &result);
    EnumWindows(InvalidateTopWindowProc, 0);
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
