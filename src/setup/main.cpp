// saeot (새옷) Native Windows 11 Administrator System Installer & Uninstaller
// - Self-extracting LZMS payload embedded in PE RCDATA #101 ("SAEZ" -> "SAEO")
// - Requires Administrator privileges (embedded UAC manifest)
// - Interactive Wizard: Experimental Terms Agreement -> Install Location (default C:\Program Files\saeot) -> Install
// - Silent Install (/S, /SILENT, --silent, /DIR="..."): auto-accepts AND visibly displays Experimental Terms notice
// - System Uninstall (/UNINSTALL, --uninstall): invokes saeot_cli uninstall + removes registry, PATH, shortcuts & files
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <compressapi.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>

#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_updater.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

using namespace saeot;

namespace {

constexpr WORD kPayloadResourceId = 101;
constexpr UINT WM_SETUP_PROGRESS  = WM_APP + 10;
constexpr UINT WM_SETUP_DONE      = WM_APP + 11;
constexpr UINT_PTR kSilentCloseTimerId = 1;

constexpr int kCtrlTermsEdit   = 1001;
constexpr int kCtrlAgreeChk    = 1002;
constexpr int kCtrlPathLabel   = 1003;
constexpr int kCtrlPathEdit    = 1004;
constexpr int kCtrlBrowseBtn   = 1005;
constexpr int kCtrlPathNote    = 1006;
constexpr int kCtrlProgBar     = 1007;
constexpr int kCtrlStatusLbl   = 1008;
constexpr int kCtrlBackBtn     = 1009;
constexpr int kCtrlNextBtn     = 1010;
constexpr int kCtrlCancelBtn   = 1011;

struct PayloadFile {
    std::wstring relPath;
    std::vector<uint8_t> data;
};

struct SetupOptions {
    bool silent = false;
    bool uninstall = false;
    bool noStart = false;
    bool testVerifyPayload = false;
    bool upgradeUi = false;
    bool upgradeCli = false;
    std::wstring installDir;
};

struct SetupState {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    HFONT fontUi = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    HICON hIcon = nullptr;
    UINT dpi = 96;
    bool korean = true;
    SetupOptions opts;

    // 0 = Terms, 1 = Location, 2 = Progress/Done
    int page = 0;
    bool working = false;
    bool completed = false;
    bool succeeded = false;
    bool hasConsole = false;
    DWORD silentStartTick = 0;
    std::wstring statusText;
    std::wstring errorText;
    std::thread worker;
};

SetupState g_st;

int ScaleDpi(int px, UINT dpi) {
    return MulDiv(px, static_cast<int>(dpi > 0 ? dpi : 96u), 96);
}

std::wstring ToCrlf(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 64);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\n' && (i == 0 || s[i - 1] != L'\r')) {
            out.push_back(L'\r');
        }
        out.push_back(s[i]);
    }
    return out;
}

std::wstring Utf8ToWide(const char* data, size_t len) {
    if (!data || len == 0) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), out.data(), n);
    return out;
}

void PrintConsoleW(const std::wstring& text) {
    if (!g_st.hasConsole || text.empty()) return;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!hOut || hOut == INVALID_HANDLE_VALUE) return;
    DWORD mode = 0;
    if (GetConsoleMode(hOut, &mode)) {
        DWORD wr = 0;
        WriteConsoleW(hOut, text.c_str(), static_cast<DWORD>(text.size()), &wr, nullptr);
    } else {
        int u8len = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        if (u8len > 0) {
            std::string u8(static_cast<size_t>(u8len), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), u8.data(), u8len, nullptr, nullptr);
            DWORD wr = 0;
            WriteFile(hOut, u8.data(), static_cast<DWORD>(u8.size()), &wr, nullptr);
        }
    }
}

const wchar_t* GetArchTagW() {
#if defined(_M_ARM64) || defined(__aarch64__)
    return L"arm64";
#elif defined(_WIN64)
    return L"x64";
#else
    return L"x86";
#endif
}

bool RunHiddenProcess(const std::wstring& cmdLine, DWORD timeoutMs = 20000, DWORD* outExit = nullptr) {
    std::wstring cmd = cmdLine;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    if (outExit) *outExit = code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

bool CreateDirectoriesRecursive(const std::wstring& dirPath) {
    std::wstring p = NormalizeDirectoryPathW(dirPath);
    if (p.empty()) return false;
    DWORD attr = GetFileAttributesW(p.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) return true;
    int res = SHCreateDirectoryExW(nullptr, p.c_str(), nullptr);
    return (res == ERROR_SUCCESS || res == ERROR_ALREADY_EXISTS || res == ERROR_FILE_EXISTS);
}

bool IsSafeRelativePath(const std::wstring& rel) {
    if (rel.empty()) return false;
    if (rel[0] == L'\\' || rel[0] == L'/' || rel.find(L':') != std::wstring::npos) return false;
    if (rel.find(L"..") != std::wstring::npos) return false;
    return true;
}

bool LoadEmbeddedPayload(std::vector<PayloadFile>& outFiles, std::wstring& outError) {
    outFiles.clear();
    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadResourceId), RT_RCDATA);
    if (!hRes) {
        outError = g_st.korean
            ? L"설치 패키지에 내장 페이로드(RCDATA #101)가 없습니다. build.ps1 -Package로 패키징된 설치 파일을 사용해 주세요."
            : L"Embedded payload (RCDATA #101) not found. Please use an installer packaged by build.ps1 -Package.";
        return false;
    }
    DWORD resSize = SizeofResource(nullptr, hRes);
    HGLOBAL hMem = LoadResource(nullptr, hRes);
    const uint8_t* raw = hMem ? static_cast<const uint8_t*>(LockResource(hMem)) : nullptr;
    if (!raw || resSize < 12 || std::memcmp(raw, "SAEZ", 4) != 0) {
        outError = g_st.korean ? L"설치 패키지 헤더가 손상되었습니다." : L"Corrupted installer payload header.";
        return false;
    }

    uint64_t uncompSize = 0;
    std::memcpy(&uncompSize, raw + 4, sizeof(uint64_t));
    if (uncompSize < 12 || uncompSize > 256ULL * 1024ULL * 1024ULL) {
        outError = g_st.korean ? L"설치 패키지 크기가 비정상적입니다." : L"Invalid uncompressed payload size.";
        return false;
    }

    DECOMPRESSOR_HANDLE hDecomp = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &hDecomp)) {
        outError = g_st.korean ? L"Windows LZMS 압축 해제기 초기화에 실패했습니다." : L"Failed to initialize Windows LZMS decompressor.";
        return false;
    }

    std::vector<uint8_t> archive(static_cast<size_t>(uncompSize));
    SIZE_T outSize = 0;
    BOOL ok = Decompress(hDecomp, raw + 12, resSize - 12, archive.data(), archive.size(), &outSize);
    CloseDecompressor(hDecomp);
    if (!ok || outSize != archive.size()) {
        outError = g_st.korean ? L"설치 패키지 압축 해제에 실패했습니다." : L"Failed to decompress installer payload.";
        return false;
    }

    if (archive.size() < 12 || std::memcmp(archive.data(), "SAEO", 4) != 0) {
        outError = g_st.korean ? L"내부 아카이브 형식이 올바르지 않습니다." : L"Invalid internal archive signature.";
        return false;
    }
    uint32_t ver = 0, fileCount = 0;
    std::memcpy(&ver, archive.data() + 4, 4);
    std::memcpy(&fileCount, archive.data() + 8, 4);
    if (ver != 1 || fileCount == 0 || fileCount > 4096) {
        outError = g_st.korean ? L"지원하지 않는 아카이브 버전입니다." : L"Unsupported internal archive version.";
        return false;
    }

    size_t pos = 12;
    outFiles.reserve(fileCount);
    for (uint32_t i = 0; i < fileCount; ++i) {
        if (pos + 4 > archive.size()) return false;
        uint32_t pathLen = 0;
        std::memcpy(&pathLen, archive.data() + pos, 4);
        pos += 4;
        if (pathLen == 0 || pathLen > 2048 || pos + pathLen + 8 > archive.size()) return false;

        std::wstring relPath = Utf8ToWide(reinterpret_cast<const char*>(archive.data() + pos), pathLen);
        pos += pathLen;
        for (wchar_t& ch : relPath) if (ch == L'/') ch = L'\\';
        if (!IsSafeRelativePath(relPath)) {
            outError = g_st.korean ? L"잘못된 상대 경로가 포함되었습니다." : L"Unsafe relative path inside payload.";
            return false;
        }

        uint64_t dataLen = 0;
        std::memcpy(&dataLen, archive.data() + pos, 8);
        pos += 8;
        if (pos + dataLen > archive.size()) return false;

        PayloadFile pf;
        pf.relPath = std::move(relPath);
        pf.data.assign(archive.data() + pos, archive.data() + pos + static_cast<size_t>(dataLen));
        pos += static_cast<size_t>(dataLen);
        outFiles.push_back(std::move(pf));
    }
    return true;
}

bool WriteFileHotSwapSafe(const std::wstring& dstPath, const uint8_t* data, size_t size) {
    size_t sl = dstPath.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        CreateDirectoriesRecursive(dstPath.substr(0, sl));
    }

    auto tryWrite = [&](const std::wstring& path) -> bool {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        size_t writtenTotal = 0;
        bool ok = true;
        while (writtenTotal < size) {
            DWORD chunk = static_cast<DWORD>(std::min<size_t>(size - writtenTotal, 1024 * 1024));
            DWORD wr = 0;
            if (!WriteFile(h, data + writtenTotal, chunk, &wr, nullptr) || wr != chunk) {
                ok = false;
                break;
            }
            writtenTotal += wr;
        }
        CloseHandle(h);
        return ok;
    };

    if (tryWrite(dstPath)) return true;

    // Active mapped hook DLL upgrade: move locked file aside and mark for deletion on reboot
    std::wstring backup = dstPath + L".old." + std::to_wstring(GetTickCount64());
    if (MoveFileExW(dstPath.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(backup.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return tryWrite(dstPath);
    }
    return false;
}

void StopExistingSaeotProcesses() {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\SaeotDaemonStopEvent");
    if (ev) {
        SetEvent(ev);
        CloseHandle(ev);
        Sleep(350);
    }
    HWND trayWnd = FindWindowW(kTrayWindowClass, nullptr);
    if (trayWnd) {
        PostMessageW(trayWnd, WM_CLOSE, 0, 0);
        Sleep(200);
    }
    RunHiddenProcess(L"taskkill /F /IM saeot_helper32.exe", 5000);
    RunHiddenProcess(L"taskkill /F /IM saeot_svc.exe", 5000);
    RunHiddenProcess(L"taskkill /F /IM saeot_tray.exe", 5000);
}

void UpdateMachinePath(const std::wstring& dir, bool add) {
    const std::wstring normDir = NormalizeDirectoryPathW(dir);
    if (normDir.empty()) return;

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
            L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment",
            0, KEY_READ | KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return;
    }

    DWORD type = 0, sz = 0;
    std::wstring cur;
    if (RegQueryValueExW(hKey, L"Path", nullptr, &type, nullptr, &sz) == ERROR_SUCCESS && sz > 0) {
        cur.resize(sz / sizeof(wchar_t), L'\0');
        if (RegQueryValueExW(hKey, L"Path", nullptr, &type, reinterpret_cast<LPBYTE>(cur.data()), &sz) == ERROR_SUCCESS) {
            while (!cur.empty() && cur.back() == L'\0') cur.pop_back();
        } else {
            cur.clear();
        }
    }

    std::vector<std::wstring> parts;
    size_t pos = 0;
    bool found = false;
    while (pos <= cur.size()) {
        size_t semi = cur.find(L';', pos);
        std::wstring item = (semi == std::wstring::npos) ? cur.substr(pos) : cur.substr(pos, semi - pos);
        if (!item.empty()) {
            std::wstring normItem = NormalizeDirectoryPathW(item);
            if (_wcsicmp(normItem.c_str(), normDir.c_str()) == 0) {
                found = true;
                if (add) parts.push_back(item);
            } else {
                parts.push_back(item);
            }
        }
        if (semi == std::wstring::npos) break;
        pos = semi + 1;
    }

    if (add && !found) {
        parts.push_back(normDir);
    }

    if ((add && !found) || (!add && found)) {
        std::wstring joined;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) joined.push_back(L';');
            joined += parts[i];
        }
        RegSetValueExW(hKey, L"Path", 0, REG_EXPAND_SZ,
            reinterpret_cast<const BYTE*>(joined.c_str()),
            static_cast<DWORD>((joined.size() + 1) * sizeof(wchar_t)));
        DWORD_PTR res = 0;
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
            reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 500, &res);
    }
    RegCloseKey(hKey);
}

std::wstring GetStartMenuShortcutPath() {
    PWSTR p = nullptr;
    std::wstring res;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_CommonPrograms, 0, nullptr, &p)) && p) {
        res = std::wstring(p) + L"\\새옷 (saeot).lnk";
        CoTaskMemFree(p);
    }
    return res;
}

void CreateStartMenuShortcut(const std::wstring& installDir) {
    std::wstring lnkPath = GetStartMenuShortcutPath();
    if (lnkPath.empty()) return;

    IShellLinkW* psl = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl))) && psl) {
        std::wstring target = installDir + L"\\saeot_tray.exe";
        psl->SetPath(target.c_str());
        psl->SetArguments(L"--preview");
        psl->SetWorkingDirectory(installDir.c_str());
        psl->SetDescription(L"새옷 (saeot) — macOS Font & Color Emoji Engine");
        psl->SetIconLocation(target.c_str(), 0);

        IPersistFile* ppf = nullptr;
        if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf))) && ppf) {
            ppf->Save(lnkPath.c_str(), TRUE);
            ppf->Release();
        }
        psl->Release();
    }
}

void RegisterSystemInstallMetadata(const std::wstring& installDir, uint64_t totalBytes) {
    const std::wstring normDir = NormalizeDirectoryPathW(installDir);
    const std::wstring setupCopy = normDir + L"\\saeot_setup.exe";
    const std::wstring trayExe   = normDir + L"\\saeot_tray.exe";
    const std::wstring cliExe    = normDir + L"\\saeot_cli.exe";

    auto setSz = [](HKEY h, const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(h, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
            static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    };
    auto setDw = [](HKEY h, const wchar_t* name, DWORD val) {
        RegSetValueExW(h, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(DWORD));
    };

    HKEY hSaeot = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot", 0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &hSaeot, nullptr) == ERROR_SUCCESS) {
        setSz(hSaeot, L"InstallDir", normDir);
        setSz(hSaeot, L"Version", kAppVersionW);
        setSz(hSaeot, L"Arch", GetArchTagW());
        setDw(hSaeot, L"InstalledBySetup", 1);
        setDw(hSaeot, L"TermsAccepted", 1);
        RegCloseKey(hSaeot);
    }

    HKEY hUninst = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot",
            0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &hUninst, nullptr) == ERROR_SUCCESS) {
        setSz(hUninst, L"DisplayName", kAppIsBetaBuild ? L"새옷 (saeot) [Beta]" : L"새옷 (saeot)");
        setSz(hUninst, L"DisplayVersion", kAppVersionW);
        setSz(hUninst, L"Publisher", L"saeot");
        setSz(hUninst, L"URLInfoAbout", L"https://sky923.github.io/saeot/");
        setSz(hUninst, L"InstallLocation", normDir);
        setSz(hUninst, L"DisplayIcon", trayExe + L",0");
        setSz(hUninst, L"UninstallString", L"\"" + setupCopy + L"\" /UNINSTALL");
        setSz(hUninst, L"QuietUninstallString", L"\"" + setupCopy + L"\" /UNINSTALL /S");
        setDw(hUninst, L"NoModify", 1);
        setDw(hUninst, L"NoRepair", 1);
        setDw(hUninst, L"EstimatedSize", static_cast<DWORD>(std::max<uint64_t>(totalBytes / 1024ULL, 1024ULL)));
        RegCloseKey(hUninst);
    }

    HKEY hAppPath = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\saeot_cli.exe",
            0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &hAppPath, nullptr) == ERROR_SUCCESS) {
        setSz(hAppPath, L"", cliExe);
        setSz(hAppPath, L"Path", normDir);
        RegCloseKey(hAppPath);
    }
}

void RemoveSystemInstallMetadata(const std::wstring& installDir) {
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\saeot_cli.exe", KEY_WOW64_64KEY, 0);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot");

    std::wstring lnk = GetStartMenuShortcutPath();
    if (!lnk.empty()) DeleteFileW(lnk.c_str());
    UpdateMachinePath(installDir, false);
}

void PostProgress(int pct, const std::wstring& msg) {
    PrintConsoleW(L"  [" + std::to_wstring(pct) + L"%] " + msg + L"\n");
    if (g_st.hwnd && IsWindow(g_st.hwnd)) {
        auto* copy = new std::wstring(msg);
        PostMessageW(g_st.hwnd, WM_SETUP_PROGRESS, static_cast<WPARAM>(pct), reinterpret_cast<LPARAM>(copy));
    }
}

bool PerformSystemInstall(const std::wstring& rawDir, std::wstring& outErr) {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring installDir = NormalizeDirectoryPathW(rawDir.empty() ? GetDefaultOfficialInstallDir() : rawDir);

    // Detect previous installation & snapshot currently hooked processes (while elevated!) so the
    // newly started saeot_tray.exe can report every running process that still holds the old hook DLL.
    std::wstring prevInstalledVer;
    {
        HKEY hPrev = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot", 0, KEY_READ | KEY_WOW64_64KEY, &hPrev) == ERROR_SUCCESS) {
            wchar_t vbuf[64]{};
            DWORD sz = sizeof(vbuf);
            if (RegQueryValueExW(hPrev, L"Version", nullptr, nullptr, reinterpret_cast<LPBYTE>(vbuf), &sz) == ERROR_SUCCESS) {
                prevInstalledVer = vbuf;
            }
            RegCloseKey(hPrev);
        }
    }
    const bool isUpgradeFlow = g_st.opts.upgradeUi || g_st.opts.upgradeCli || !prevInstalledVer.empty();
    PendingUpgradeReport upgradeReport{};
    if (isUpgradeFlow && !g_st.opts.upgradeCli) {
        FILETIME ftNow{};
        GetSystemTimeAsFileTime(&ftNow);
        ULARGE_INTEGER uNow{};
        uNow.LowPart  = ftNow.dwLowDateTime;
        uNow.HighPart = ftNow.dwHighDateTime;
        upgradeReport.valid                 = true;
        upgradeReport.fromVersion           = prevInstalledVer.empty() ? L"previous" : prevInstalledVer;
        upgradeReport.toVersion             = kAppVersionW;
        upgradeReport.upgradeStartTime100ns = uNow.QuadPart;
        upgradeReport.preUpgradeHooked      = EnumerateHookedProcesses();
    }

    PostProgress(8, g_st.korean ? L"설치 패키지 압축을 해제하는 중..." : L"Decompressing installer payload...");
    std::vector<PayloadFile> files;
    if (!LoadEmbeddedPayload(files, outErr)) {
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return false;
    }

    PostProgress(20, g_st.korean ? L"기존 실행 중인 새옷 프로세스를 정리하는 중..." : L"Stopping existing saeot processes...");
    StopExistingSaeotProcesses();

    if (!CreateDirectoriesRecursive(installDir)) {
        outErr = g_st.korean ? (L"설치 폴더를 생성할 수 없습니다: " + installDir) : (L"Failed to create install directory: " + installDir);
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return false;
    }

    uint64_t totalBytes = 0;
    for (size_t i = 0; i < files.size(); ++i) {
        int pct = 25 + static_cast<int>((i * 45) / std::max<size_t>(1, files.size()));
        PostProgress(pct, (g_st.korean ? L"파일 설치 중: " : L"Installing: ") + files[i].relPath);
        std::wstring dst = installDir + L"\\" + files[i].relPath;
        if (!WriteFileHotSwapSafe(dst, files[i].data.data(), files[i].data.size())) {
            outErr = (g_st.korean ? L"파일 쓰기에 실패했습니다: " : L"Failed to write file: ") + dst;
            if (SUCCEEDED(hrCom)) CoUninitialize();
            return false;
        }
        totalBytes += files[i].data.size();
    }

    // Copy installer executable into InstallDir so Windows Settings -> Installed Apps can uninstall cleanly
    wchar_t selfPath[MAX_PATH * 2]{};
    if (GetModuleFileNameW(nullptr, selfPath, _countof(selfPath)) > 0) {
        std::wstring dstSetup = installDir + L"\\saeot_setup.exe";
        if (_wcsicmp(selfPath, dstSetup.c_str()) != 0) {
            CopyFileW(selfPath, dstSetup.c_str(), FALSE);
        }
    }

    PostProgress(74, g_st.korean ? L"AppContainer / LPAC 및 프로그램 데이터 권한 설정 중..." : L"Configuring AppContainer/LPAC and data ACLs...");
    for (const wchar_t* dll : { L"\\saeot_hook64.dll", L"\\saeot_hook32.dll", L"\\saeot_hookarm64.dll" }) {
        std::wstring p = installDir + dll;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
            GrantAppContainerReadExecuteAcl(p);
        }
    }
    const std::wstring progData = GetSaeotDataDir();
    const std::wstring progLogs = progData + L"\\logs";
    CreateDirectoriesRecursive(progLogs);
    RunHiddenProcess(L"icacls \"" + progData + L"\" /grant \"*S-1-5-32-545:(OI)(CI)M\" /Q", 8000);
    RunHiddenProcess(L"icacls \"" + progLogs + L"\" /grant \"*S-1-5-32-545:(OI)(CI)M\" /grant \"*S-1-15-2-1:(OI)(CI)M\" /grant \"*S-1-15-2-2:(OI)(CI)M\" /Q", 8000);

    PostProgress(84, g_st.korean ? L"시스템 설치 경로, PATH 및 시작 메뉴 등록 중..." : L"Registering system install metadata, PATH & shortcut...");
    RegisterSystemInstallMetadata(installDir, totalBytes);
    UpdateMachinePath(installDir, true);
    CreateStartMenuShortcut(installDir);

    if (upgradeReport.valid && !g_st.opts.upgradeCli) {
        SavePendingUpgradeReport(upgradeReport);
    } else if (g_st.opts.upgradeCli) {
        // CLI displays the restart-required process list directly in the console; clear any stale UI report.
        DeleteFileW(GetPendingUpgradeReportPath().c_str());
    }

    if (!g_st.opts.noStart) {
        PostProgress(92, g_st.korean ? L"saeot_cli install로 자동 시작 등록 및 엔진 시작 중..." : L"Registering startup tasks & starting engine via saeot_cli install...");
        std::wstring cliPath = installDir + L"\\saeot_cli.exe";
        if (GetFileAttributesW(cliPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            RunHiddenProcess(L"\"" + cliPath + L"\" install", 25000);
        }
    }

    PostProgress(100, g_st.korean ? (L"설치 완료: " + installDir) : (L"Installation complete: " + installDir));
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return true;
}

bool PerformSystemUninstall(std::wstring& outErr) {
    const SaeotInstallStatus inst = QuerySaeotInstallStatus(0);
    std::wstring installDir = inst.hasOfficialInstallRecord ? inst.registeredInstallDir : GetExecutableDirectory();
    installDir = NormalizeDirectoryPathW(installDir);

    PostProgress(20, g_st.korean ? L"saeot_cli uninstall 실행 중 (엔진 중지 및 순정 복원)..." : L"Running saeot_cli uninstall & restoring native fonts...");
    std::wstring cliPath = installDir + L"\\saeot_cli.exe";
    if (GetFileAttributesW(cliPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        RunHiddenProcess(L"\"" + cliPath + L"\" uninstall", 20000);
    } else {
        StopExistingSaeotProcesses();
        NativeRegistryGuard::RestoreNativeWindowsSettings();
        BroadcastSystemFontRefresh();
    }

    PostProgress(60, g_st.korean ? L"레지스트리, PATH 및 시작 메뉴 항목 정리 중..." : L"Removing registry entries, PATH & Start Menu shortcut...");
    RemoveSystemInstallMetadata(installDir);

    PostProgress(85, g_st.korean ? L"설치된 프로그램 파일 제거 중..." : L"Removing installed files...");
    // Remove non-self files immediately, then schedule directory cleanup after setup process exits
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((installDir + L"\\*").c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if (_wcsicmp(fd.cFileName, L"saeot_setup.exe") == 0) continue;
            std::wstring p = installDir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RunHiddenProcess(L"cmd.exe /c rmdir /s /q \"" + p + L"\"", 5000);
            } else if (!DeleteFileW(p.c_str())) {
                MoveFileExW(p.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }

    // Spawn delayed self-cleanup for saeot_setup.exe & empty folder
    std::wstring cleanupCmd = L"cmd.exe /c ping -n 3 127.0.0.1 >nul & rmdir /s /q \"" + installDir + L"\"";
    STARTUPINFOW si{ sizeof(si) }; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cleanupCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    PostProgress(100, g_st.korean ? L"새옷 (saeot) 제거 및 Windows 11 순정 복원이 완료되었습니다." : L"saeot has been uninstalled and native Windows 11 rendering restored.");
    (void)outErr;
    return true;
}

std::wstring BrowseForFolder(HWND owner, const std::wstring& initialDir) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, reinterpret_cast<void**>(&dlg))) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        if (!initialDir.empty()) {
            IShellItem* initItem = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initialDir.c_str(), nullptr, IID_IShellItem, reinterpret_cast<void**>(&initItem))) && initItem) {
                dlg->SetFolder(initItem);
                initItem->Release();
            }
        }
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return result;
}

void RecreateFonts(UINT dpi) {
    g_st.dpi = dpi > 0 ? dpi : 96;
    if (g_st.fontUi)    DeleteObject(g_st.fontUi);
    if (g_st.fontBold)  DeleteObject(g_st.fontBold);
    if (g_st.fontSmall) DeleteObject(g_st.fontSmall);
    g_st.fontUi = CreateFontW(-ScaleDpi(13, g_st.dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_st.fontBold = CreateFontW(-ScaleDpi(16, g_st.dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_st.fontSmall = CreateFontW(-ScaleDpi(12, g_st.dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void UpdatePageVisibility(HWND hwnd) {
    auto show = [&](int id, bool vis) {
        if (HWND c = GetDlgItem(hwnd, id)) ShowWindow(c, vis ? SW_SHOW : SW_HIDE);
    };

    if (g_st.opts.silent) {
        // Silent Auto-Consent Window: shows Experimental Terms (auto-checked) + Install Path + Live Progress!
        show(kCtrlTermsEdit, true);
        show(kCtrlAgreeChk,  true);
        show(kCtrlPathLabel, false);
        show(kCtrlPathEdit,  false);
        show(kCtrlBrowseBtn, false);
        show(kCtrlPathNote,  true);
        show(kCtrlProgBar,   true);
        show(kCtrlStatusLbl, true);
        show(kCtrlBackBtn,   false);
        show(kCtrlNextBtn,   false);
        show(kCtrlCancelBtn, false);
        return;
    }

    show(kCtrlTermsEdit, g_st.page == 0);
    show(kCtrlAgreeChk,  g_st.page == 0);
    show(kCtrlPathLabel, g_st.page == 1);
    show(kCtrlPathEdit,  g_st.page == 1);
    show(kCtrlBrowseBtn, g_st.page == 1);
    show(kCtrlPathNote,  g_st.page == 1);
    show(kCtrlProgBar,   g_st.page == 2);
    show(kCtrlStatusLbl, g_st.page == 2);

    show(kCtrlBackBtn,   g_st.page == 1);
    show(kCtrlNextBtn,   true);
    show(kCtrlCancelBtn, !g_st.completed);

    if (g_st.page == 0) {
        SetDlgItemTextW(hwnd, kCtrlNextBtn, g_st.korean ? L"다음 >" : L"Next >");
        bool agreed = (SendDlgItemMessageW(hwnd, kCtrlAgreeChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
        EnableWindow(GetDlgItem(hwnd, kCtrlNextBtn), agreed ? TRUE : FALSE);
        EnableWindow(GetDlgItem(hwnd, kCtrlCancelBtn), TRUE);
    } else if (g_st.page == 1) {
        SetDlgItemTextW(hwnd, kCtrlBackBtn, g_st.korean ? L"< 이전" : L"< Back");
        SetDlgItemTextW(hwnd, kCtrlNextBtn, g_st.korean ? L"설치 시작" : L"Install");
        EnableWindow(GetDlgItem(hwnd, kCtrlNextBtn), TRUE);
        EnableWindow(GetDlgItem(hwnd, kCtrlCancelBtn), TRUE);
    } else {
        SetDlgItemTextW(hwnd, kCtrlNextBtn, g_st.korean ? L"완료" : L"Finish");
        EnableWindow(GetDlgItem(hwnd, kCtrlNextBtn), g_st.completed ? TRUE : FALSE);
        EnableWindow(GetDlgItem(hwnd, kCtrlCancelBtn), FALSE);
    }
    InvalidateRect(hwnd, nullptr, TRUE);
}

void LayoutSetupWindow(HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int W = rc.right - rc.left;
    const int H = rc.bottom - rc.top;
    const UINT dpi = g_st.dpi;
    auto S = [&](int px) { return ScaleDpi(px, dpi); };
    const int m = S(20);
    const int cw = W - m * 2;
    const int hdrH = S(78);

    auto place = [&](int id, int x, int y, int w, int h, HFONT f) {
        if (HWND c = GetDlgItem(hwnd, id)) {
            SetWindowPos(c, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        }
    };

    if (g_st.opts.silent) {
        const int termsTop = hdrH + S(12);
        const int termsH = std::max<int>(S(150), H - hdrH - S(150));
        place(kCtrlTermsEdit, m, termsTop, cw, termsH, g_st.fontSmall);
        place(kCtrlAgreeChk,  m, termsTop + termsH + S(8), cw, S(24), g_st.fontUi);
        place(kCtrlPathNote,  m, termsTop + termsH + S(36), cw, S(22), g_st.fontSmall);
        place(kCtrlProgBar,   m, H - S(58), cw, S(20), g_st.fontUi);
        place(kCtrlStatusLbl, m, H - S(32), cw, S(22), g_st.fontSmall);
        return;
    }

    const int bodyTop = hdrH + S(14);
    const int footY = H - S(50);
    const int bodyH = footY - bodyTop - S(14);

    // Page 0: Terms Agreement
    place(kCtrlTermsEdit, m, bodyTop, cw, bodyH - S(34), g_st.fontSmall);
    place(kCtrlAgreeChk,  m, bodyTop + bodyH - S(26), cw, S(24), g_st.fontUi);

    // Page 1: Install Location
    place(kCtrlPathLabel, m, bodyTop + S(8), cw, S(22), g_st.fontUi);
    const int browseW = S(112);
    place(kCtrlPathEdit,  m, bodyTop + S(34), cw - browseW - S(8), S(28), g_st.fontUi);
    place(kCtrlBrowseBtn, m + cw - browseW, bodyTop + S(34), browseW, S(28), g_st.fontUi);
    place(kCtrlPathNote,  m, bodyTop + S(78), cw, S(130), g_st.fontSmall);

    // Page 2: Progress
    place(kCtrlStatusLbl, m, bodyTop + S(26), cw, S(26), g_st.fontUi);
    place(kCtrlProgBar,   m, bodyTop + S(60), cw, S(24), g_st.fontUi);

    // Footer buttons
    const int btnW = S(104), btnH = S(32), gap = S(8);
    place(kCtrlCancelBtn, W - m - btnW, footY, btnW, btnH, g_st.fontUi);
    place(kCtrlNextBtn,   W - m - btnW * 2 - gap, footY, btnW, btnH, g_st.fontUi);
    place(kCtrlBackBtn,   W - m - btnW * 3 - gap * 2, footY, btnW, btnH, g_st.fontUi);
}

void StartWorker(HWND hwnd) {
    if (g_st.working || g_st.completed || g_st.worker.joinable()) return;
    g_st.working = true;
    g_st.completed = false;
    g_st.succeeded = false;
    g_st.errorText.clear();
    // Immediately disable navigation/install buttons before spawning worker so rapid double-clicks
    // or queued Enter key presses can NEVER re-enter StartWorker!
    if (HWND hNext   = GetDlgItem(hwnd, kCtrlNextBtn))   EnableWindow(hNext, FALSE);
    if (HWND hBack   = GetDlgItem(hwnd, kCtrlBackBtn))   EnableWindow(hBack, FALSE);
    if (HWND hCancel = GetDlgItem(hwnd, kCtrlCancelBtn)) EnableWindow(hCancel, FALSE);
    if (HWND hBrowse = GetDlgItem(hwnd, kCtrlBrowseBtn)) EnableWindow(hBrowse, FALSE);
    if (!g_st.opts.silent) {
        g_st.page = 2;
        UpdatePageVisibility(hwnd);
    }

    const std::wstring targetDir = g_st.opts.installDir;
    const bool doUninstall = g_st.opts.uninstall;
    g_st.worker = std::thread([hwnd, targetDir, doUninstall]() {
        std::wstring err;
        bool ok = doUninstall ? PerformSystemUninstall(err) : PerformSystemInstall(targetDir, err);
        g_st.succeeded = ok;
        g_st.errorText = err;
        g_st.working = false;
        g_st.completed = true;
        if (hwnd && IsWindow(hwnd)) {
            PostMessageW(hwnd, WM_SETUP_DONE, ok ? 1 : 0, 0);
        }
    });
}

LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_st.hwnd = hwnd;
            RECT workRc{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{ sizeof(mi) };
            if (mon && GetMonitorInfoW(mon, &mi)) workRc = mi.rcWork;
            const int workW = std::max<int>(320, (workRc.right - workRc.left) - 16);
            const int workH = std::max<int>(240, (workRc.bottom - workRc.top) - 16);
            const int baseH = g_st.opts.silent ? 440 : 500;
            const UINT rawDpi = GetDpiForWindow(hwnd);
            const UINT fitDpi = std::max<UINT>(72u, std::min<UINT>(
                static_cast<UINT>(MulDiv(workW, 96, 660)),
                static_cast<UINT>(MulDiv(workH, 96, baseH))));
            RecreateFonts(std::min<UINT>(rawDpi >= 96u ? rawDpi : 96u, fitDpi));
            BOOL useLight = FALSE;
            DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &useLight, sizeof(useLight));
            DWORD corner = 2; // DWMWCP_ROUND
            DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

            std::wstring termsText = ToCrlf(i18n::Tr("terms.body"));
            CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", termsText.c_str(),
                WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlTermsEdit)), g_st.hInst, nullptr);

            const wchar_t* chkText = nullptr;
            if (g_st.opts.silent) {
                chkText = kAppIsBetaBuild
                    ? (g_st.korean ? L"베타 버전 사용자 약관에 자동 동의되었습니다 (조용한 설치 모드)"
                                   : L"Beta Version User Terms auto-accepted (Silent Install Mode)")
                    : (g_st.korean ? L"정식 버전 사용자 약관에 자동 동의되었습니다 (조용한 설치 모드)"
                                   : L"Release Version User Terms auto-accepted (Silent Install Mode)");
            } else {
                chkText = kAppIsBetaBuild
                    ? (g_st.korean ? L"위 베타 버전 안내 및 사용자 약관의 모든 내용에 동의합니다 (필수)"
                                   : L"I agree to all terms of the Beta Version User Terms above (Required)")
                    : (g_st.korean ? L"위 정식 버전 사용자 약관의 모든 내용에 동의합니다 (필수)"
                                   : L"I agree to all terms of the Release Version User Terms above (Required)");
            }
            HWND hChk = CreateWindowW(L"BUTTON", chkText, WS_CHILD | BS_AUTOCHECKBOX | WS_TABSTOP,
                0, 0, 100, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlAgreeChk)), g_st.hInst, nullptr);
            if (g_st.opts.silent) {
                SendMessageW(hChk, BM_SETCHECK, BST_CHECKED, 0);
                EnableWindow(hChk, FALSE);
            }

            CreateWindowW(L"STATIC", g_st.korean ? L"설치 폴더 (기본: C:\\Program Files\\saeot):" : L"Install Folder (Default: C:\\Program Files\\saeot):",
                WS_CHILD, 0, 0, 100, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlPathLabel)), g_st.hInst, nullptr);
            CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_st.opts.installDir.c_str(),
                WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
                0, 0, 100, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlPathEdit)), g_st.hInst, nullptr);
            CreateWindowW(L"BUTTON", g_st.korean ? L"찾아보기..." : L"Browse...",
                WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlBrowseBtn)), g_st.hInst, nullptr);

            std::wstring note = g_st.opts.silent
                ? ((g_st.korean ? L"설치 경로: " : L"Install Location: ") + g_st.opts.installDir)
                : (g_st.korean
                    ? L"★ 관리자 권한으로 시스템에 설치됩니다.\r\n"
                      L"• Hook DLL에 AppContainer/LPAC(WinUI 3 · UWP · Edge) 권한 자동 부여\r\n"
                      L"• 공식 설치 경로 등록 (환경설정 패널에서 정상 설치 여부 실시간 표시)\r\n"
                      L"• saeot_cli PATH 등록 및 Windows 시작 시 자동 실행 등록\r\n"
                      L"• 제거는 Windows 설정 [앱] 또는 'saeot_cli uninstall'로 언제든 가능합니다."
                    : L"★ Installing system-wide with Administrator privileges.\r\n"
                      L"• Automatically grants AppContainer/LPAC ACLs for WinUI 3 / UWP / Edge\r\n"
                      L"• Registers official install path (verified live in Settings panel)\r\n"
                      L"• Registers saeot_cli in System PATH & elevated startup tasks\r\n"
                      L"• Uninstall anytime via Windows Installed Apps or 'saeot_cli uninstall'.");
            CreateWindowW(L"STATIC", note.c_str(), WS_CHILD,
                0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlPathNote)), g_st.hInst, nullptr);

            HWND hProg = CreateWindowW(PROGRESS_CLASSW, nullptr, WS_CHILD | PBS_SMOOTH,
                0, 0, 100, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlProgBar)), g_st.hInst, nullptr);
            SendMessageW(hProg, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

            CreateWindowW(L"STATIC", g_st.korean ? L"준비 중..." : L"Preparing...", WS_CHILD,
                0, 0, 100, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlStatusLbl)), g_st.hInst, nullptr);

            CreateWindowW(L"BUTTON", L"< Back", WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 32, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlBackBtn)), g_st.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"Next >", WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON,
                0, 0, 100, 32, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlNextBtn)), g_st.hInst, nullptr);
            CreateWindowW(L"BUTTON", g_st.korean ? L"취소" : L"Cancel", WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 32, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlCancelBtn)), g_st.hInst, nullptr);

            LayoutSetupWindow(hwnd);
            UpdatePageVisibility(hwnd);

            if (g_st.opts.silent || g_st.opts.uninstall) {
                g_st.silentStartTick = GetTickCount();
                StartWorker(hwnd);
            }
            return 0;
        }
        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wParam);
            if (newDpi >= 96u) {
                RecreateFonts(newDpi);
                if (const RECT* suggested = reinterpret_cast<const RECT*>(lParam)) {
                    SetWindowPos(hwnd, nullptr,
                        suggested->left, suggested->top,
                        suggested->right - suggested->left, suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
                LayoutSetupWindow(hwnd);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdcStatic = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdcStatic, RGB(255, 255, 255));
            SetTextColor(hdcStatic, RGB(24, 24, 27));
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const int W = rc.right - rc.left;
            const int hdrH = ScaleDpi(78, g_st.dpi);

            // Clean emerald-tinted Windows 11 header bar
            HBRUSH hBg = CreateSolidBrush(RGB(236, 253, 245));
            RECT hRc{ 0, 0, W, hdrH };
            FillRect(hdc, &hRc, hBg);
            DeleteObject(hBg);

            HPEN hSep = CreatePen(PS_SOLID, 1, RGB(167, 243, 208));
            HGDIOBJ oldP = SelectObject(hdc, hSep);
            MoveToEx(hdc, 0, hdrH - 1, nullptr);
            LineTo(hdc, W, hdrH - 1);
            SelectObject(hdc, oldP);
            DeleteObject(hSep);

            if (g_st.hIcon) {
                const int icSz = ScaleDpi(40, g_st.dpi);
                DrawIconEx(hdc, ScaleDpi(20, g_st.dpi), ScaleDpi(19, g_st.dpi), g_st.hIcon, icSz, icSz, 0, nullptr, DI_NORMAL);
            }

            SetBkMode(hdc, TRANSPARENT);
            std::wstring title, sub;
            if (g_st.opts.uninstall) {
                title = g_st.korean ? L"새옷 (saeot) 시스템 제거" : L"Uninstall saeot";
                sub   = g_st.korean ? L"백그라운드 엔진을 중지하고 Windows 11 순정 폰트 상태로 복원합니다."
                                    : L"Stopping engine and restoring Windows 11 native font rendering.";
            } else if (g_st.opts.silent) {
                title = kAppIsBetaBuild
                    ? (g_st.korean ? L"새옷 (saeot) 자동 설치 — 베타 버전 약관 자동 동의됨"
                                   : L"saeot Silent Setup — Beta Terms Auto-Accepted")
                    : (g_st.korean ? L"새옷 (saeot) 자동 설치 — 정식 버전 약관 자동 동의됨"
                                   : L"saeot Silent Setup — Release Terms Auto-Accepted");
                sub   = kAppIsBetaBuild
                    ? (g_st.korean ? L"조용한 설치 모드입니다. 아래 베타 버전 사용자 약관에 자동 동의하고 시스템에 설치합니다."
                                   : L"Silent installation mode: Beta Version User Terms are displayed and auto-accepted.")
                    : (g_st.korean ? L"조용한 설치 모드입니다. 아래 정식 버전 사용자 약관에 자동 동의하고 시스템에 설치합니다."
                                   : L"Silent installation mode: Release Version User Terms are displayed and auto-accepted.");
            } else if (g_st.page == 0) {
                title = kAppIsBetaBuild
                    ? (g_st.korean ? L"새옷 (saeot) 베타 버전 — 사용자 약관 동의"
                                   : L"saeot Beta Version — User Terms Agreement")
                    : (g_st.korean ? L"새옷 (saeot) 정식 버전 — 사용자 약관 동의"
                                   : L"saeot Release Version — User Terms Agreement");
                sub   = kAppIsBetaBuild
                    ? (g_st.korean ? L"1/3 단계 · 설치를 진행하려면 아래 베타 버전 약관을 확인하고 동의해 주세요."
                                   : L"Step 1 of 3 · Please review and accept the Beta Version User Terms.")
                    : (g_st.korean ? L"1/3 단계 · 설치를 진행하려면 아래 정식 버전 약관을 확인하고 동의해 주세요."
                                   : L"Step 1 of 3 · Please review and accept the Release Version User Terms.");
            } else if (g_st.page == 1) {
                title = g_st.korean ? L"설치 위치 선택 (관리자 권한)" : L"Choose Install Location (Administrator)";
                sub   = g_st.korean ? L"2/3 단계 · 기본 경로(C:\\Program Files\\saeot)를 사용하거나 원하는 폴더를 지정하세요."
                                    : L"Step 2 of 3 · Use the default Program Files folder or choose a custom directory.";
            } else {
                title = g_st.completed
                    ? (g_st.succeeded ? (g_st.korean ? L"새옷 (saeot) 설치 완료" : L"saeot Installation Complete")
                                      : (g_st.korean ? L"설치 중 오류 발생" : L"Installation Failed"))
                    : (g_st.korean ? L"새옷 (saeot) 설치 중..." : L"Installing saeot...");
                sub = g_st.korean ? L"3/3 단계 · 파일 복사, 권한 설정 및 자동 시작 등록을 진행합니다."
                                  : L"Step 3 of 3 · Copying files, applying ACLs, and registering startup.";
            }

            HGDIOBJ oldF = SelectObject(hdc, g_st.fontBold);
            SetTextColor(hdc, RGB(6, 95, 70));
            RECT tRc{ ScaleDpi(74, g_st.dpi), ScaleDpi(14, g_st.dpi), W - ScaleDpi(20, g_st.dpi), ScaleDpi(40, g_st.dpi) };
            DrawTextW(hdc, title.c_str(), -1, &tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            SelectObject(hdc, g_st.fontSmall);
            SetTextColor(hdc, RGB(51, 65, 85));
            RECT sRc{ ScaleDpi(74, g_st.dpi), ScaleDpi(42, g_st.dpi), W - ScaleDpi(20, g_st.dpi), ScaleDpi(66, g_st.dpi) };
            DrawTextW(hdc, sub.c_str(), -1, &sRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(hdc, oldF);

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SETUP_PROGRESS: {
            int pct = static_cast<int>(wParam);
            auto* msgPtr = reinterpret_cast<std::wstring*>(lParam);
            SendDlgItemMessageW(hwnd, kCtrlProgBar, PBM_SETPOS, static_cast<WPARAM>(pct), 0);
            if (msgPtr) {
                SetDlgItemTextW(hwnd, kCtrlStatusLbl, msgPtr->c_str());
                delete msgPtr;
            }
            return 0;
        }
        case WM_SETUP_DONE: {
            bool ok = (wParam != 0);
            if (g_st.worker.joinable()) g_st.worker.join();
            if (!ok && !g_st.errorText.empty()) {
                SetDlgItemTextW(hwnd, kCtrlStatusLbl, g_st.errorText.c_str());
            }
            if (g_st.opts.silent) {
                // Ensure the silent auto-consent Terms window stays readable for at least 1800ms
                DWORD elapsed = GetTickCount() - g_st.silentStartTick;
                DWORD waitMs = (elapsed < 1800) ? (1800 - elapsed) : 250;
                SetTimer(hwnd, kSilentCloseTimerId, waitMs, nullptr);
            } else {
                UpdatePageVisibility(hwnd);
                if (!ok && !g_st.errorText.empty()) {
                    MessageBoxW(hwnd, g_st.errorText.c_str(), L"새옷 (saeot) Setup", MB_OK | MB_ICONERROR);
                }
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == kSilentCloseTimerId) {
                KillTimer(hwnd, kSilentCloseTimerId);
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (code != BN_CLICKED && id != IDOK && id != IDCANCEL) break;
            if (g_st.working) return 0;
            if (id == kCtrlAgreeChk) {
                UpdatePageVisibility(hwnd);
                return 0;
            }
            if (id == kCtrlBrowseBtn) {
                static bool s_browsing = false;
                if (s_browsing) return 0;
                s_browsing = true;
                if (HWND hb = GetDlgItem(hwnd, kCtrlBrowseBtn)) EnableWindow(hb, FALSE);
                wchar_t buf[MAX_PATH * 2]{};
                GetDlgItemTextW(hwnd, kCtrlPathEdit, buf, _countof(buf));
                std::wstring picked = BrowseForFolder(hwnd, buf);
                if (!picked.empty()) {
                    // Append \saeot if user picked a parent folder like D:\Apps
                    std::wstring norm = NormalizeDirectoryPathW(picked);
                    size_t sl = norm.find_last_of(L"\\/");
                    std::wstring leaf = (sl != std::wstring::npos) ? norm.substr(sl + 1) : norm;
                    if (_wcsicmp(leaf.c_str(), L"saeot") != 0) {
                        norm += L"\\saeot";
                    }
                    SetDlgItemTextW(hwnd, kCtrlPathEdit, norm.c_str());
                }
                if (HWND hb = GetDlgItem(hwnd, kCtrlBrowseBtn)) EnableWindow(hb, TRUE);
                s_browsing = false;
                return 0;
            }
            if (id == kCtrlBackBtn && g_st.page == 1) {
                g_st.page = 0;
                UpdatePageVisibility(hwnd);
                return 0;
            }
            if (id == kCtrlNextBtn) {
                if (g_st.page == 0) {
                    if (SendDlgItemMessageW(hwnd, kCtrlAgreeChk, BM_GETCHECK, 0, 0) != BST_CHECKED) {
                        return 0;
                    }
                    g_st.page = 1;
                    UpdatePageVisibility(hwnd);
                } else if (g_st.page == 1) {
                    wchar_t buf[MAX_PATH * 2]{};
                    GetDlgItemTextW(hwnd, kCtrlPathEdit, buf, _countof(buf));
                    std::wstring chosen = NormalizeDirectoryPathW(buf);
                    if (chosen.size() < 4 || chosen[1] != L':') {
                        MessageBoxW(hwnd,
                            g_st.korean ? L"올바른 설치 경로(예: C:\\Program Files\\saeot)를 입력해 주세요."
                                        : L"Please enter a valid installation path (e.g. C:\\Program Files\\saeot).",
                            L"새옷 (saeot) Setup", MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    g_st.opts.installDir = chosen;
                    StartWorker(hwnd);
                } else if (g_st.completed) {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            if ((id == kCtrlCancelBtn || id == IDCANCEL) && !g_st.working) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (g_st.working) return 0;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(g_st.succeeded ? 0 : 1);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ParseCommandLine(SetupOptions& opts) {
    opts.installDir = GetDefaultOfficialInstallDir();
    // If already installed previously, default to existing install location for smooth upgrades
    const SaeotInstallStatus curInst = QuerySaeotInstallStatus(0);
    if (curInst.hasOfficialInstallRecord && !curInst.registeredInstallDir.empty()) {
        opts.installDir = curInst.registeredInstallDir;
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        std::wstring low = a;
        std::transform(low.begin(), low.end(), low.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });

        if (low == L"/s" || low == L"/silent" || low == L"/verysilent" || low == L"--silent" || low == L"-s") {
            opts.silent = true;
        } else if (low == L"/uninstall" || low == L"--uninstall" || low == L"/u") {
            opts.uninstall = true;
        } else if (low == L"/nostart" || low == L"--no-start") {
            opts.noStart = true;
        } else if (low == L"/test-verify-payload" || low == L"--test-verify-payload") {
            opts.testVerifyPayload = true;
        } else if (low == L"/upgrade-ui" || low == L"--upgrade-ui" || low == L"/upgrade" || low == L"--upgrade") {
            opts.upgradeUi = true;
        } else if (low == L"/upgrade-cli" || low == L"--upgrade-cli") {
            opts.upgradeCli = true;
        } else if (low.rfind(L"/dir=", 0) == 0) {
            opts.installDir = NormalizeDirectoryPathW(a.substr(5));
        } else if (low.rfind(L"--dir=", 0) == 0) {
            opts.installDir = NormalizeDirectoryPathW(a.substr(6));
        } else if ((low == L"/dir" || low == L"--dir") && i + 1 < argc) {
            opts.installDir = NormalizeDirectoryPathW(argv[++i]);
        }
    }
    LocalFree(argv);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    g_st.hInst = hInst;
    g_st.hasConsole = (AttachConsole(ATTACH_PARENT_PROCESS) != FALSE);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    i18n::Initialize();
    i18n::SetLanguage(LoadLanguageFromIni());
    g_st.korean = (i18n::GetActiveLanguageCode() == L"ko");

    ParseCommandLine(g_st.opts);

    // Payload integrity self-test mode (used by automated build verification)
    if (g_st.opts.testVerifyPayload) {
        std::vector<PayloadFile> files;
        std::wstring err;
        bool ok = LoadEmbeddedPayload(files, err);
        PrintConsoleW(ok ? (L"[OK] Payload verified: " + std::to_wstring(files.size()) + L" files\n")
                         : (L"[FAIL] " + err + L"\n"));
        CoUninitialize();
        return ok ? 0 : 1;
    }

    // Single-instance cross-process guard: prevents double-clicked installers or concurrent
    // Tray + CLI upgrades from running two setup pipelines simultaneously and corrupting files!
    bool setupAlreadyRunning = false;
    HANDLE hSetupMutex = CreateMediumIlMutex(kMutexSetupInstanceName, TRUE, &setupAlreadyRunning);
    struct SetupMutexReleaser {
        HANDLE h = nullptr;
        ~SetupMutexReleaser() {
            if (h) {
                ReleaseMutex(h);
                CloseHandle(h);
            }
        }
    } setupMutexGuard{ hSetupMutex };

    if (hSetupMutex && setupAlreadyRunning) {
        setupMutexGuard.h = nullptr;
        CloseHandle(hSetupMutex);
        HWND existing = FindWindowW(L"SaeotSystemSetupWindowClass", nullptr);
        if (existing && IsWindow(existing)) {
            ShowWindow(existing, SW_SHOWNORMAL);
            SetForegroundWindow(existing);
        }
        const std::wstring busyMsg = g_st.korean
            ? L"이미 새옷 (saeot) 설치 또는 제거 프로그램이 실행 중입니다. 완료 후 다시 시도해 주세요."
            : L"Another saeot setup or uninstaller instance is already running. Please wait for it to finish.";
        PrintConsoleW(L"[BUSY] " + busyMsg + L"\n");
        if (!g_st.opts.silent && (!existing || !IsWindow(existing))) {
            MessageBoxW(nullptr, busyMsg.c_str(), L"새옷 (saeot) Setup", MB_OK | MB_ICONINFORMATION);
        }
        CoUninitialize();
        return g_st.opts.silent ? 1 : 0;
    }

    if (g_st.opts.uninstall && !g_st.opts.silent) {
        int ans = MessageBoxW(nullptr,
            g_st.korean ? L"새옷 (saeot)을 시스템에서 완전히 제거하고 Windows 11 기본 폰트 렌더링으로 복원하시겠습니까?"
                        : L"Uninstall saeot completely and restore Windows 11 native font rendering?",
            g_st.korean ? L"새옷 (saeot) 제거 확인" : L"Confirm Uninstall — saeot",
            MB_YESNO | MB_ICONQUESTION);
        if (ans != IDYES) {
            CoUninitialize();
            return 0;
        }
    }

    if (g_st.opts.silent) {
        PrintConsoleW(L"\n========================================================================\n");
        PrintConsoleW(kAppIsBetaBuild
            ? (g_st.korean ? L"  새옷 (saeot) 조용한 설치 — 베타 버전 사용자 약관 (자동 동의됨)\n"
                           : L"  saeot Silent Setup — Beta Version User Terms (Auto-Accepted)\n")
            : (g_st.korean ? L"  새옷 (saeot) 조용한 설치 — 정식 버전 사용자 약관 (자동 동의됨)\n"
                           : L"  saeot Silent Setup — Release Version User Terms (Auto-Accepted)\n"));
        PrintConsoleW(L"========================================================================\n");
        PrintConsoleW(i18n::Tr("terms.body") + L"\n\n");
        PrintConsoleW((g_st.korean ? L"[자동 동의됨] 설치 경로: " : L"[Auto-Accepted] Install Directory: ") + g_st.opts.installDir + L"\n");
    }

    // Headless Session 0 fallback (e.g. non-interactive CI / SYSTEM remote deploy)
    DWORD sessionId = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &sessionId);
    if (g_st.opts.silent && sessionId == 0) {
        std::wstring err;
        bool ok = g_st.opts.uninstall ? PerformSystemUninstall(err) : PerformSystemInstall(g_st.opts.installDir, err);
        if (!ok && !err.empty()) PrintConsoleW(L"[ERROR] " + err + L"\n");
        CoUninitialize();
        return ok ? 0 : 1;
    }

    g_st.hIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc   = SetupWndProc;
    wc.hInstance     = hInst;
    wc.hIcon         = g_st.hIcon;
    wc.hIconSm       = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotSystemSetupWindowClass";
    RegisterClassExW(&wc);

    const UINT sysDpi = GetDpiForSystem();
    RECT workRc{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workRc, 0);
    const int workW = std::max<int>(320, (workRc.right - workRc.left) - 16);
    const int workH = std::max<int>(240, (workRc.bottom - workRc.top) - 16);
    const int baseH = g_st.opts.silent ? 440 : 500;
    const UINT maxDpiW = static_cast<UINT>(MulDiv(workW, 96, 660));
    const UINT maxDpiH = static_cast<UINT>(MulDiv(workH, 96, baseH));
    const UINT effDpi  = std::min<UINT>(sysDpi, std::max<UINT>(72u, std::min(maxDpiW, maxDpiH)));
    const int winW = ScaleDpi(660, effDpi);
    const int winH = ScaleDpi(baseH, effDpi);
    const int posX = workRc.left + std::max<int>(0, ((workRc.right - workRc.left) - winW) / 2);
    const int posY = workRc.top  + std::max<int>(0, ((workRc.bottom - workRc.top) - winH) / 2);

    std::wstring winTitle = g_st.opts.uninstall
        ? (g_st.korean ? L"새옷 (saeot) 제거" : L"Uninstall saeot")
        : (kAppIsBetaBuild
            ? (g_st.korean ? L"새옷 (saeot) 설치 [베타 버전]" : L"saeot Setup [Beta Version]")
            : (g_st.korean ? L"새옷 (saeot) 설치 [정식 버전]" : L"saeot Setup [Release Version]"));

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, winTitle.c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        posX, posY, winW, winH, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) {
        CoUninitialize();
        return 1;
    }

    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (g_st.worker.joinable()) g_st.worker.join();
    if (g_st.fontUi)    DeleteObject(g_st.fontUi);
    if (g_st.fontBold)  DeleteObject(g_st.fontBold);
    if (g_st.fontSmall) DeleteObject(g_st.fontSmall);
    if (g_st.hIcon)     DestroyIcon(g_st.hIcon);
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
