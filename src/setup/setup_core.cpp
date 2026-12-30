#include "setup_core.h"

#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_system_icons.h"
#include "../common/saeot_task_broker.h"
#include "../common/saeot_updater.h"

#include <compressapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <cwctype>

namespace saeot::setup {

namespace {

std::wstring Utf8ToWide(const char* data, size_t len) {
    if (!data || len == 0) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), out.data(), n);
    return out;
}

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& ch : s) ch = static_cast<wchar_t>(towlower(ch));
    return s;
}

const wchar_t* SetupL5(bool koreanHint, const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
    const std::wstring lang = saeot::i18n::GetActiveLanguageCode();
    if (lang == L"ja") return ja;
    if (lang == L"zh-tw" || lang == L"zh-hk" || lang == L"zh-mo" || lang.rfind(L"zh-hant", 0) == 0) return zhTw;
    if (lang == L"zh-cn" || lang == L"zh" || lang.rfind(L"zh-", 0) == 0) return zhCn;
    return koreanHint ? ko : en;
}

void CollectStageFilesRecursive(
    const std::wstring& rootDir,
    const std::wstring& relPrefix,
    std::vector<std::wstring>& outRelPaths)
{
    const std::wstring searchDir = relPrefix.empty() ? rootDir : (rootDir + L"\\" + relPrefix);
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((searchDir + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring rel = relPrefix.empty() ? std::wstring(fd.cFileName) : (relPrefix + L"\\" + fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            CollectStageFilesRecursive(rootDir, rel, outRelPaths);
        } else {
            outRelPaths.push_back(std::move(rel));
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

bool IsTargetProcessName(const wchar_t* exeName) noexcept {
    if (!exeName) return false;
    return _wcsicmp(exeName, L"saeot_helper32.exe") == 0 ||
           _wcsicmp(exeName, L"saeot_svc.exe") == 0 ||
           _wcsicmp(exeName, L"saeot_tray.exe") == 0 ||
           _wcsicmp(exeName, L"winfont_helper32.exe") == 0 ||
           _wcsicmp(exeName, L"winfont_svc.exe") == 0 ||
           _wcsicmp(exeName, L"winfont_tray.exe") == 0;
}

} // namespace

const wchar_t* GetArchTagW() noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    return L"arm64";
#elif defined(_WIN64)
    return L"x64";
#else
    return L"x86";
#endif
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

bool RunHiddenProcess(const std::wstring& cmdLine, DWORD timeoutMs, DWORD* outExit) {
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

    // Active mapped hook DLL / runtime DLL upgrade: move locked file aside and mark for deletion on reboot
    std::wstring backup = dstPath + L".old." + std::to_wstring(GetTickCount64());
    if (MoveFileExW(dstPath.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(backup.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return tryWrite(dstPath);
    }
    return false;
}

bool CopyFileHotSwapSafe(const std::wstring& srcPath, const std::wstring& dstPath) {
    size_t sl = dstPath.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        CreateDirectoriesRecursive(dstPath.substr(0, sl));
    }
    if (CopyFileW(srcPath.c_str(), dstPath.c_str(), FALSE)) {
        return true;
    }
    std::wstring backup = dstPath + L".old." + std::to_wstring(GetTickCount64());
    if (MoveFileExW(dstPath.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(backup.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return CopyFileW(srcPath.c_str(), dstPath.c_str(), FALSE) != FALSE;
    }
    return false;
}

bool CopyDirectoryRecursive(const std::wstring& srcDir, const std::wstring& dstDir, std::wstring& outErr) {
    const std::wstring normSrc = NormalizeDirectoryPathW(srcDir);
    const std::wstring normDst = NormalizeDirectoryPathW(dstDir);
    if (!CreateDirectoriesRecursive(normDst)) {
        outErr = L"Failed to create directory: " + normDst;
        return false;
    }
    std::vector<std::wstring> rels;
    CollectStageFilesRecursive(normSrc, L"", rels);
    for (const auto& rel : rels) {
        if (!CopyFileHotSwapSafe(normSrc + L"\\" + rel, normDst + L"\\" + rel)) {
            outErr = L"Failed to copy file: " + rel;
            return false;
        }
    }
    return true;
}

void DeleteDirectoryRecursiveTracked(const std::wstring& dirPath, bool& outAnyLocked) {
    const std::wstring norm = NormalizeDirectoryPathW(dirPath);
    if (norm.size() < 4) return;
    DWORD attr = GetFileAttributesW(norm.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return;

    // Never recurse into symlinks/junctions; just unlink the reparse point itself.
    if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        if (!RemoveDirectoryW(norm.c_str()) && !DeleteFileW(norm.c_str())) {
            DWORD err = GetLastError();
            if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                MoveFileExW(norm.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                outAnyLocked = true;
            }
        }
        return;
    }

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((norm + L"\\*").c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring p = norm + L"\\" + fd.cFileName;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                DeleteDirectoryRecursiveTracked(p, outAnyLocked);
            } else {
                SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (!DeleteFileW(p.c_str())) {
                    DWORD err = GetLastError();
                    if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                        MoveFileExW(p.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                        outAnyLocked = true;
                    }
                }
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }

    SetFileAttributesW(norm.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (!RemoveDirectoryW(norm.c_str())) {
        DWORD err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
            MoveFileExW(norm.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            outAnyLocked = true;
        }
    }
}

void DeleteRegistrySubtreeView(HKEY root, const wchar_t* subKey, REGSAM wowFlag) {
    HKEY hSub = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_ALL_ACCESS | wowFlag, &hSub) == ERROR_SUCCESS) {
        RegDeleteTreeW(hSub, nullptr);
        RegCloseKey(hSub);
    }
    RegDeleteKeyExW(root, subKey, wowFlag, 0);
}

bool IsPreservedUserSettingsFileName(const wchar_t* fileName) noexcept {
    if (!fileName) return false;
    return _wcsicmp(fileName, L"saeot.ini") == 0 ||
           _wcsicmp(fileName, L"font_sub.ini") == 0 ||
           _wcsicmp(fileName, L"mac_input.ini") == 0 ||
           _wcsicmp(fileName, L"system_settings.ini") == 0;
}

bool IsPathInsideDirectory(const std::wstring& filePath, const std::wstring& dirPath) {
    std::wstring normDir = NormalizeDirectoryPathW(dirPath);
    if (normDir.size() < 4 || filePath.size() <= normDir.size()) return false;
    std::wstring prefix = normDir + L"\\";
    return _wcsnicmp(filePath.c_str(), prefix.c_str(), prefix.size()) == 0;
}

void DeleteDirectoryRecursiveBestEffort(const std::wstring& dirPath) {
    bool dummyLocked = false;
    DeleteDirectoryRecursiveTracked(dirPath, dummyLocked);
}

void CleanupSaeotUserDataDirectories(
    const std::wstring& progDataDir,
    const std::wstring& localDataDir,
    const std::wstring& tempUpgradeDir,
    bool deleteUserSettings,
    bool* outAnyLocked)
{
    bool anyLocked = false;

    // 1. Always clean temporary upgrade staging folder (%TEMP%\saeot-upgrade)
    if (!tempUpgradeDir.empty()) {
        DeleteDirectoryRecursiveTracked(tempUpgradeDir, anyLocked);
    }

    // 2. Deduplicate data directories (in case fallback mapped both to the same location)
    std::vector<std::wstring> dataDirs;
    auto pushUniqueDir = [&](const std::wstring& raw) {
        std::wstring norm = NormalizeDirectoryPathW(raw);
        if (norm.size() < 4) return;
        for (const auto& existing : dataDirs) {
            if (_wcsicmp(existing.c_str(), norm.c_str()) == 0) return;
        }
        dataDirs.push_back(std::move(norm));
    };
    pushUniqueDir(progDataDir);
    pushUniqueDir(localDataDir);

    for (const auto& dir : dataDirs) {
        DWORD attr = GetFileAttributesW(dir.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;

        if (deleteUserSettings) {
            DeleteDirectoryRecursiveTracked(dir, anyLocked);
        } else {
            // Keep ONLY user configuration files (saeot.ini, font_sub.ini); remove all caches, logs,
            // symbol fonts, and runtime artifacts, then remove the folder itself if nothing remained.
            bool preservedAny = false;
            WIN32_FIND_DATAW fd{};
            HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
            if (hFind != INVALID_HANDLE_VALUE) {
                do {
                    if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                    std::wstring p = dir + L"\\" + fd.cFileName;
                    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                        DeleteDirectoryRecursiveTracked(p, anyLocked);
                    } else if (IsPreservedUserSettingsFileName(fd.cFileName)) {
                        preservedAny = true;
                    } else {
                        SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                        if (!DeleteFileW(p.c_str())) {
                            DWORD err = GetLastError();
                            if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                                MoveFileExW(p.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                                anyLocked = true;
                            }
                        }
                    }
                } while (FindNextFileW(hFind, &fd));
                FindClose(hFind);
            }
            if (!preservedAny) {
                // Nothing was preserved in this dir (e.g., %LOCALAPPDATA%\saeot held only icon/cache) -> remove empty dir
                RemoveDirectoryW(dir.c_str());
            }
        }
    }

    if (outAnyLocked) *outAnyLocked = anyLocked;
}

void SchedulePostExitUninstallCleanup(const std::wstring& selfExePath, const std::wstring& installDir) {
    const std::wstring normDir = NormalizeDirectoryPathW(installDir);
    if (normDir.size() < 4) return;

    wchar_t tmpDir[MAX_PATH]{};
    DWORD n = GetTempPathW(_countof(tmpDir), tmpDir);
    std::wstring workDir = (n > 0 && n < _countof(tmpDir)) ? std::wstring(tmpDir) : L"C:\\Windows\\Temp";

    // Release any current working directory handle on installDir before spawning detached cleanup!
    SetCurrentDirectoryW(workDir.c_str());

    const std::wstring installedSetupExe = normDir + L"\\saeot_setup.exe";
    std::wstring targetSetup = IsPathInsideDirectory(selfExePath, normDir) ? selfExePath : installedSetupExe;

    // Retry up to 6 times (~5s total) after saeot_setup.exe exits so AV/OS image-mapping teardown
    // releases saeot_setup.exe and removes installDir cleanly (if any hooked DLL is still mapped
    // in another open app, PendingFileRenameOperations registered by PerformSystemUninstall removes it on reboot).
    std::wstring cmd =
        L"cmd.exe /d /c \"for /L %i in (1,1,6) do ("
        L"ping -n 2 127.0.0.1 >nul & "
        L"del /f /q \"" + targetSetup + L"\" >nul 2>&1 & "
        L"rd /s /q \"" + normDir + L"\" >nul 2>&1 & "
        L"if not exist \"" + normDir + L"\" exit /b 0)\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, workDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

SetupOptions ParseSetupCommandLine(int argc, wchar_t** argv) {
    SetupOptions opts{};
    // Default to existing registered official install dir for smooth upgrades
    SaeotInstallStatus curSt = QuerySaeotInstallStatus(0);
    opts.installDir = curSt.hasOfficialInstallRecord
        ? curSt.registeredInstallDir
        : GetDefaultOfficialInstallDir();

    auto stripQuotes = [](std::wstring v) -> std::wstring {
        if (v.size() >= 2 && v.front() == L'"' && v.back() == L'"') {
            v = v.substr(1, v.size() - 2);
        }
        return v;
    };

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i] ? argv[i] : L"";
        std::wstring low = ToLowerW(a);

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
        } else if (low == L"/delete-settings" || low == L"--delete-settings" ||
                   low == L"/purge" || low == L"--purge" ||
                   low == L"/purge-data" || low == L"--purge-data" ||
                   low == L"/delsettings") {
            opts.userDataPolicy = UninstallUserDataPolicy::Delete;
        } else if (low == L"/keep-settings" || low == L"--keep-settings" ||
                   low == L"/keep-data" || low == L"--keep-data" ||
                   low == L"/keepsettings") {
            opts.userDataPolicy = UninstallUserDataPolicy::Keep;
        } else if (low.rfind(L"/dir=", 0) == 0 || low.rfind(L"--dir=", 0) == 0) {
            size_t eq = a.find(L'=');
            std::wstring val = stripQuotes(a.substr(eq + 1));
            if (!val.empty()) opts.installDir = NormalizeDirectoryPathW(val);
        } else if ((low == L"/dir" || low == L"--dir") && i + 1 < argc) {
            std::wstring val = stripQuotes(argv[++i]);
            if (!val.empty()) opts.installDir = NormalizeDirectoryPathW(val);
        } else if (low.rfind(L"--stage-dir=", 0) == 0) {
            size_t eq = a.find(L'=');
            std::wstring val = stripQuotes(a.substr(eq + 1));
            if (!val.empty()) opts.stageDir = NormalizeDirectoryPathW(val);
        } else if (low == L"--stage-dir" && i + 1 < argc) {
            std::wstring val = stripQuotes(argv[++i]);
            if (!val.empty()) opts.stageDir = NormalizeDirectoryPathW(val);
        } else if (low.rfind(L"--setup-exe=", 0) == 0) {
            size_t eq = a.find(L'=');
            std::wstring val = stripQuotes(a.substr(eq + 1));
            if (!val.empty()) opts.setupExePath = val;
        } else if (low == L"--setup-exe" && i + 1 < argc) {
            std::wstring val = stripQuotes(argv[++i]);
            if (!val.empty()) opts.setupExePath = val;
        }
    }
    return opts;
}

bool LoadEmbeddedPayload(HMODULE hModule, bool korean, std::vector<PayloadFile>& outFiles, std::wstring& outError) {
    auto L5 = [&](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return SetupL5(korean, ko, en, ja, zhCn, zhTw);
    };
    outFiles.clear();
    HRSRC hRes = FindResourceW(hModule, MAKEINTRESOURCEW(kPayloadResourceId), RT_RCDATA);
    if (!hRes) {
        outError = L5(
            L"설치 패키지에 내장 페이로드(RCDATA #101)가 없습니다. build.ps1 -Package로 패키징된 설치 파일을 사용해 주세요.",
            L"Embedded payload (RCDATA #101) not found. Please use an installer packaged by build.ps1 -Package.",
            L"インストーラーに埋め込みペイロード（RCDATA #101）が見つかりません。build.ps1 -Package で生成されたインストーラーをご使用ください。",
            L"安装包中未找到内嵌载荷（RCDATA #101）。请使用通过 build.ps1 -Package 打包的安装程序。",
            L"安裝封裝中找不到內嵌資料（RCDATA #101）。請使用透過 build.ps1 -Package 封裝的安裝程式。");
        return false;
    }
    DWORD resSize = SizeofResource(hModule, hRes);
    HGLOBAL hMem = LoadResource(hModule, hRes);
    const uint8_t* raw = hMem ? static_cast<const uint8_t*>(LockResource(hMem)) : nullptr;
    if (!raw || resSize < 12 || std::memcmp(raw, "SAEZ", 4) != 0) {
        outError = L5(L"설치 패키지 헤더가 손상되었습니다.", L"Corrupted installer payload header.", L"インストーラーパッケージのヘッダーが破損しています。", L"安装包头部已损坏。", L"安裝封裝標頭已損毀。");
        return false;
    }

    uint64_t uncompSize = 0;
    std::memcpy(&uncompSize, raw + 4, sizeof(uint64_t));
    if (uncompSize < 12 || uncompSize > 512ULL * 1024ULL * 1024ULL) {
        outError = L5(L"설치 패키지 크기가 비정상적입니다.", L"Invalid uncompressed payload size.", L"展開後のパッケージサイズが不正です。", L"解压后的安装包大小无效。", L"解壓縮後的安裝封裝大小無效。");
        return false;
    }

    DECOMPRESSOR_HANDLE hDecomp = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &hDecomp)) {
        outError = L5(L"Windows LZMS 압축 해제기 초기화에 실패했습니다.", L"Failed to initialize Windows LZMS decompressor.", L"Windows LZMS 展開エンジンの初期化に失敗しました。", L"无法初始化 Windows LZMS 解压缩器。", L"無法初始化 Windows LZMS 解壓縮器。");
        return false;
    }

    std::vector<uint8_t> archive(static_cast<size_t>(uncompSize));
    SIZE_T outSize = 0;
    BOOL ok = Decompress(hDecomp, raw + 12, resSize - 12, archive.data(), archive.size(), &outSize);
    CloseDecompressor(hDecomp);
    if (!ok || outSize != archive.size()) {
        outError = L5(L"설치 패키지 압축 해제에 실패했습니다.", L"Failed to decompress installer payload.", L"インストーラーパッケージの展開に失敗しました。", L"安装包解压失败。", L"安裝封裝解壓縮失敗。");
        return false;
    }

    if (archive.size() < 12 || std::memcmp(archive.data(), "SAEO", 4) != 0) {
        outError = L5(L"내부 아카이브 형식이 올바르지 않습니다.", L"Invalid internal archive signature.", L"内部アーカイブの署名が不正です。", L"内部归档签名无效。", L"內部封存檔簽章無效。");
        return false;
    }
    uint32_t ver = 0, fileCount = 0;
    std::memcpy(&ver, archive.data() + 4, 4);
    std::memcpy(&fileCount, archive.data() + 8, 4);
    if (ver != 1 || fileCount == 0 || fileCount > 8192) {
        outError = L5(L"지원하지 않는 아카이브 버전입니다.", L"Unsupported internal archive version.", L"サポートされていないアーカイブバージョンです。", L"不支持的内部归档版本。", L"不支援的內部封存檔版本。");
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
            outError = L5(L"잘못된 상대 경로가 포함되었습니다.", L"Unsafe relative path inside payload.", L"ペイロード内に不正な相対パスが含まれています。", L"载荷中包含不安全的相对路径。", L"封裝中包含不安全的相對路徑。");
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

bool LoadEmbeddedPayloadFromExePath(const std::wstring& exePath, bool korean, std::vector<PayloadFile>& outFiles, std::wstring& outError) {
    outFiles.clear();
    if (exePath.empty() || GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    HMODULE hMod = LoadLibraryExW(
        exePath.c_str(), nullptr,
        LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!hMod) {
        return false;
    }
    const bool ok = LoadEmbeddedPayload(hMod, korean, outFiles, outError);
    FreeLibrary(hMod);
    return ok;
}

static std::wstring BasenameLowerW(const std::wstring& relPath) {
    size_t sl = relPath.find_last_of(L"\\/");
    return ToLowerW((sl == std::wstring::npos) ? relPath : relPath.substr(sl + 1u));
}

bool IsSetupTempExcludedBinary(const std::wstring& relPath) noexcept {
    try {
        const std::wstring name = BasenameLowerW(relPath);
        return name == L"saeot_helper32.exe" ||
               name == L"saeot_hook32.dll" ||
               name == L"saeot_hook64.dll" ||
               name == L"saeot_hookarm64.dll" ||
               name == L"saeot_svc.exe" ||
               name == L"saeot_cli.exe";
    } catch (...) {
        return false;
    }
}

bool IsSetupUninstallTempExcludedFile(const std::wstring& relPath) noexcept {
    try {
        if (IsSetupTempExcludedBinary(relPath)) return true;
        const std::wstring name = BasenameLowerW(relPath);
        if (name == L"saeot_setup.exe") return true;
        if (name.find(L".old.") != std::wstring::npos || name.find(L".bak.") != std::wstring::npos) {
            return true;
        }
        return false;
    } catch (...) {
        return false;
    }
}

bool IsSetupWizardCommandLine(const std::wstring& cmdLine) noexcept {
    try {
        if (cmdLine.empty()) return false;
        const std::wstring low = ToLowerW(cmdLine);
        return low.find(L"--setup-wizard") != std::wstring::npos;
    } catch (...) {
        return false;
    }
}

bool IsOptionalWow64CompanionFile(const std::wstring& relPath) noexcept {
#if defined(_WIN64)
    try {
        const std::wstring name = BasenameLowerW(relPath);
        return name == L"saeot_helper32.exe" || name == L"saeot_hook32.dll";
    } catch (...) {
        return false;
    }
#else
    (void)relPath;
    return false;
#endif
}

int InstallFilePriority(const std::wstring& relPath) noexcept {
    try {
        if (IsOptionalWow64CompanionFile(relPath)) return 2;
        const std::wstring name = BasenameLowerW(relPath);
        if (name == L"saeot_tray.exe" ||
            name == L"mainwindow.xbf" ||
            name == L"app.xbf" ||
            name == L"setupwindow.xbf" ||
            name == L"resources.pri" ||
            name == L"saeot_svc.exe" ||
            name == L"saeot_cli.exe" ||
            name == L"saeot_hook64.dll" ||
            name == L"saeot_hookarm64.dll" ||
            name == L"saeot_hook32.dll") {
            return 0;
        }
        return 1;
    } catch (...) {
        return 1;
    }
}

bool ExtractEmbeddedPayloadToDir(HMODULE hModule, const std::wstring& stageDir, bool korean, std::wstring& outError) {
    auto L5 = [&](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return SetupL5(korean, ko, en, ja, zhCn, zhTw);
    };
    std::vector<PayloadFile> files;
    if (!LoadEmbeddedPayload(hModule, korean, files, outError)) {
        return false;
    }
    if (!CreateDirectoriesRecursive(stageDir)) {
        outError = std::wstring(L5(L"임시 스테이징 폴더를 생성할 수 없습니다: ", L"Failed to create staging directory: ", L"一時ステージングフォルダーを作成できません: ", L"无法创建临时暂存目录: ", L"無法建立暫存資料夾: ")) + stageDir;
        return false;
    }
    for (const auto& pf : files) {
        std::wstring dst = stageDir + L"\\" + pf.relPath;
        if (!WriteFileHotSwapSafe(dst, pf.data.data(), pf.data.size())) {
            outError = std::wstring(L5(L"임시 파일 추출 실패: ", L"Failed extracting staged file: ", L"一時ファイルの展開に失敗しました: ", L"解压暂存文件失败: ", L"解壓縮暫存檔案失敗: ")) + pf.relPath;
            return false;
        }
    }
    return true;
}

bool ExtractWinUiRuntimePayloadToDir(HMODULE hModule, const std::wstring& stageDir, bool korean, std::wstring& outError) {
    auto L5 = [&](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return SetupL5(korean, ko, en, ja, zhCn, zhTw);
    };
    std::vector<PayloadFile> files;
    if (!LoadEmbeddedPayload(hModule, korean, files, outError)) {
        return false;
    }
    if (!CreateDirectoriesRecursive(stageDir)) {
        outError = std::wstring(L5(L"임시 스테이징 폴더를 생성할 수 없습니다: ", L"Failed to create staging directory: ", L"一時ステージングフォルダーを作成できません: ", L"无法创建临时暂存目录: ", L"無法建立暫存資料夾: ")) + stageDir;
        return false;
    }
    for (const auto& pf : files) {
        // Never drop hook/helper/service binaries into %TEMP% (avoids AV %TEMP%-dropper false positives).
        // PerformSystemInstall reads the complete payload directly from setupExePath's RCDATA #101.
        if (IsSetupTempExcludedBinary(pf.relPath)) continue;
        std::wstring dst = stageDir + L"\\" + pf.relPath;
        if (!WriteFileHotSwapSafe(dst, pf.data.data(), pf.data.size())) {
            outError = std::wstring(L5(L"임시 파일 추출 실패: ", L"Failed extracting staged file: ", L"一時ファイルの展開に失敗しました: ", L"解压暂存文件失败: ", L"解壓縮暫存檔案失敗: ")) + pf.relPath;
            return false;
        }
    }
    return true;
}

bool CopyWinUiRuntimeForUninstallToDir(const std::wstring& srcDir, const std::wstring& stageDir, std::wstring& outErr) {
    const std::wstring normSrc = NormalizeDirectoryPathW(srcDir);
    const std::wstring normDst = NormalizeDirectoryPathW(stageDir);
    if (!CreateDirectoriesRecursive(normDst)) {
        outErr = L"Failed to create directory: " + normDst;
        return false;
    }
    std::vector<std::wstring> rels;
    CollectStageFilesRecursive(normSrc, L"", rels);
    for (const auto& rel : rels) {
        if (IsSetupUninstallTempExcludedFile(rel)) continue;
        if (!CopyFileHotSwapSafe(normSrc + L"\\" + rel, normDst + L"\\" + rel)) {
            outErr = L"Failed to copy file: " + rel;
            return false;
        }
    }
    return true;
}

void StopExistingSaeotProcessesExceptSelf() {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\SaeotDaemonStopEvent");
    if (ev) {
        SetEvent(ev);
        CloseHandle(ev);
        Sleep(350);
    }

    const DWORD selfPid = GetCurrentProcessId();
    HWND trayWnd = FindWindowW(kTrayWindowClass, nullptr);
    if (trayWnd) {
        DWORD trayPid = 0;
        GetWindowThreadProcessId(trayWnd, &trayPid);
        if (trayPid != 0 && trayPid != selfPid) {
            PostMessageW(trayWnd, WM_CLOSE, 0, 0);
            Sleep(250);
        }
    }

    // Terminate any lingering saeot daemon/helper/tray instances EXCEPT selfPid AND any active
    // WinUI 3 Setup/Uninstall wizard (`saeot_tray.exe --setup-wizard ...`)!
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.th32ProcessID <= 4 || pe.th32ProcessID == selfPid) continue;
                if (!IsTargetProcessName(pe.szExeFile)) continue;
                if (_wcsicmp(pe.szExeFile, L"saeot_tray.exe") == 0) {
                    std::wstring cmdLine;
                    if (QueryProcessCommandLineW(pe.th32ProcessID, cmdLine) &&
                        IsSetupWizardCommandLine(cmdLine)) {
                        continue;
                    }
                }
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    WaitForSingleObject(hProc, 1500);
                    CloseHandle(hProc);
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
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
        res = std::wstring(p) + L"\\새옷 (Saeot).lnk";
        CoTaskMemFree(p);
    }
    return res;
}

void CreateStartMenuShortcut(const std::wstring& installDir) {
    std::wstring lnkPath = GetStartMenuShortcutPath();
    if (lnkPath.empty()) return;

    // Remove any existing shortcut first so NTFS updates legacy lowercase "새옷 (saeot).lnk"
    // to the canonical capitalized "새옷 (Saeot).lnk" filename on in-place upgrades.
    DeleteFileW(lnkPath.c_str());

    IShellLinkW* psl = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl))) && psl) {
        std::wstring target = installDir + L"\\saeot_tray.exe";
        psl->SetPath(target.c_str());
        psl->SetArguments(L"--preview");
        psl->SetWorkingDirectory(installDir.c_str());
        psl->SetDescription(L"새옷 (Saeot) — macOS Font & Color Emoji Engine");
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
    const std::wstring normDir   = NormalizeDirectoryPathW(installDir);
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
        setSz(hUninst, L"DisplayName", kAppIsBetaBuild ? L"새옷 (Saeot) [Beta]" : L"새옷 (Saeot)");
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
    // Delete both 64-bit and 32-bit (WOW6432Node) HKLM install/uninstall/AppPaths keys
    DeleteRegistrySubtreeView(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot", KEY_WOW64_64KEY);
    DeleteRegistrySubtreeView(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot", KEY_WOW64_64KEY);
    DeleteRegistrySubtreeView(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\saeot_cli.exe", KEY_WOW64_64KEY);
    DeleteRegistrySubtreeView(HKEY_LOCAL_MACHINE, L"SOFTWARE\\saeot", KEY_WOW64_32KEY);
    DeleteRegistrySubtreeView(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\saeot", KEY_WOW64_32KEY);
    DeleteRegistrySubtreeView(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\saeot_cli.exe", KEY_WOW64_32KEY);

    // Delete per-user saeot registry metadata, toast AppUserModelId, and HKCU Run entries
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\saeot");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\AppUserModelId\\saeot.Desktop");
    HKEY hRun = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &hRun) == ERROR_SUCCESS) {
        RegDeleteValueW(hRun, L"SaeotService");
        RegDeleteValueW(hRun, L"SaeotTray");
        RegDeleteValueW(hRun, L"WinFontService");
        RegDeleteValueW(hRun, L"WinFontTray");
        RegCloseKey(hRun);
    }

    // Delete All-Users and Current-User Start Menu shortcuts
    std::wstring lnk = GetStartMenuShortcutPath();
    if (!lnk.empty()) DeleteFileW(lnk.c_str());
    PWSTR userPrograms = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &userPrograms)) && userPrograms) {
        std::wstring userLnk = std::wstring(userPrograms) + L"\\새옷 (Saeot).lnk";
        DeleteFileW(userLnk.c_str());
        CoTaskMemFree(userPrograms);
    }

    UpdateMachinePath(installDir, false);
}

bool PerformSystemInstall(
    const SetupOptions& opts,
    bool korean,
    const SetupProgressCallback& onProgress,
    std::wstring& outErr,
    InstallOutcomeInfo* outInfo)
{
    auto emit = [&](int pct, const std::wstring& msg) {
        if (onProgress) onProgress(pct, msg);
    };

    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring installDir = NormalizeDirectoryPathW(
        opts.installDir.empty() ? GetDefaultOfficialInstallDir() : opts.installDir);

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

    const bool isUpgradeFlow = opts.upgradeUi || opts.upgradeCli || !prevInstalledVer.empty();
    PendingUpgradeReport upgradeReport{};
    if (isUpgradeFlow && !opts.upgradeCli) {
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

    std::vector<PayloadFile> memFiles;
    std::vector<std::wstring> stagedRelPaths;
    bool useMemPayload = false;

    auto L5 = [&](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return SetupL5(korean, ko, en, ja, zhCn, zhTw);
    };

    // Prefer loading the complete payload directly from setupExePath's embedded LZMS RCDATA #101
    // (or current EXE's RCDATA #101) so hook/helper binaries are written directly to Program Files
    // without ever touching %TEMP%. Fall back to stageDir only when no embedded payload exists.
    emit(8, L5(L"설치 패키지 압축을 해제하는 중...", L"Decompressing installer payload...", L"インストーラーパッケージを展開中...", L"正在解压安装包...", L"正在解壓縮安裝封裝..."));
    std::wstring payloadErr;
    if (!opts.setupExePath.empty() && LoadEmbeddedPayloadFromExePath(opts.setupExePath, korean, memFiles, payloadErr)) {
        useMemPayload = true;
    } else if (LoadEmbeddedPayload(nullptr, korean, memFiles, payloadErr)) {
        useMemPayload = true;
    } else if (!opts.stageDir.empty() && GetFileAttributesW(opts.stageDir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        emit(10, L5(L"스테이징된 설치 파일 목록을 확인하는 중...", L"Scanning staged installation files...", L"ステージング済みファイル一覧を確認中...", L"正在扫描暂存的安装文件...", L"正在掃描暫存的安裝檔案..."));
        CollectStageFilesRecursive(opts.stageDir, L"", stagedRelPaths);
        if (stagedRelPaths.empty()) {
            outErr = L5(L"스테이징 폴더에 설치할 파일이 없습니다.", L"No installation files found in staging directory.", L"ステージングフォルダーにインストール用ファイルがありません。", L"暂存目录中未找到可安装的文件。", L"暫存資料夾中找不到可安裝的檔案。");
            if (SUCCEEDED(hrCom)) CoUninitialize();
            return false;
        }
    } else {
        outErr = payloadErr.empty()
            ? L5(L"설치 패키지를 읽을 수 없습니다.", L"Unable to load installer payload.", L"インストーラーパッケージを読み込めません。", L"无法读取安装包载荷。", L"無法讀取安裝封裝資料。")
            : payloadErr;
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return false;
    }

    emit(20, L5(L"기존 실행 중인 새옷 프로세스를 정리하는 중...", L"Stopping existing saeot processes...", L"実行中の saeot プロセスを終了中...", L"正在停止现有的 saeot 进程...", L"正在停止執行中的 saeot 處理程序..."));
    StopExistingSaeotProcessesExceptSelf();

    if (!CreateDirectoriesRecursive(installDir)) {
        outErr = std::wstring(L5(L"설치 폴더를 생성할 수 없습니다: ", L"Failed to create install directory: ", L"インストールフォルダーを作成できません: ", L"无法创建安装目录: ", L"無法建立安裝資料夾: ")) + installDir;
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return false;
    }

    // Sort files by install priority:
    //   0 = core paired executables & XAML resources (saeot_tray.exe + MainWindow.xbf + resources.pri + saeot_svc.exe + primary hook)
    //   1 = WinUI runtime DLLs, lang packs & docs
    //   2 = optional WoW64 32-bit companions on 64-bit hosts (saeot_helper32.exe, saeot_hook32.dll)
    // Core paired files are backed up before replacement and automatically rolled back if any critical
    // write fails, guaranteeing saeot_tray.exe and MainWindow.xbf can NEVER become version-mismatched.
    struct BackupPair {
        std::wstring dst;
        std::wstring bak;
    };
    std::vector<BackupPair> rollbackBackups;
    const ULONGLONG txnTick = GetTickCount64();

    auto rollbackAll = [&]() {
        for (auto it = rollbackBackups.rbegin(); it != rollbackBackups.rend(); ++it) {
            DeleteFileW(it->dst.c_str());
            MoveFileExW(it->bak.c_str(), it->dst.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    };
    auto cleanupBackupsOnSuccess = [&]() {
        for (const auto& bp : rollbackBackups) {
            if (!DeleteFileW(bp.bak.c_str())) {
                MoveFileExW(bp.bak.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            }
        }
    };
    auto backupCoreBeforeReplace = [&](const std::wstring& dst, size_t idx) {
        if (GetFileAttributesW(dst.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        std::wstring bak = dst + L".bak." + std::to_wstring(txnTick) + L"." + std::to_wstring(idx);
        if (MoveFileExW(dst.c_str(), bak.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            rollbackBackups.push_back({ dst, std::move(bak) });
        }
    };

    uint64_t totalBytes = 0;
    bool anyOptionalWow64Skipped = false;
    if (useMemPayload) {
        std::stable_sort(memFiles.begin(), memFiles.end(), [](const PayloadFile& a, const PayloadFile& b) {
            return InstallFilePriority(a.relPath) < InstallFilePriority(b.relPath);
        });
        for (size_t i = 0; i < memFiles.size(); ++i) {
            const auto& pf = memFiles[i];
            int pct = 25 + static_cast<int>((i * 45) / std::max<size_t>(1, memFiles.size()));
            if (i % 4 == 0 || i + 1 == memFiles.size()) {
                emit(pct, std::wstring(L5(L"파일 설치 중: ", L"Installing: ", L"ファイルをインストール中: ", L"正在安装文件: ", L"正在安裝檔案: ")) + pf.relPath);
            }
            const std::wstring dst = installDir + L"\\" + pf.relPath;
            const int prio = InstallFilePriority(pf.relPath);
            if (prio == 0) {
                backupCoreBeforeReplace(dst, i);
            }
            bool ok = WriteFileHotSwapSafe(dst, pf.data.data(), pf.data.size());
            if (!ok) {
                Sleep(300);
                ok = WriteFileHotSwapSafe(dst, pf.data.data(), pf.data.size());
            }
            if (!ok) {
                const DWORD errCode = GetLastError();
                if (IsOptionalWow64CompanionFile(pf.relPath)) {
                    // Optional 32-bit WoW64 helper/hook blocked by AV: never abort & brick core 64-bit install.
                    anyOptionalWow64Skipped = true;
                    LogRenderFailure(
                        DiagLevel::Warn, L"SETUP", L"av_blocked_optional_wow64", L"PerformSystemInstall",
                        L"Optional 32-bit companion skipped during install (possibly blocked by AV): " + pf.relPath,
                        errCode, 0, 0, nullptr, nullptr, true);
                    continue;
                }
                rollbackAll();
                outErr = std::wstring(L5(L"파일 쓰기에 실패했습니다: ", L"Failed to write file: ", L"ファイルの書き込みに失敗しました: ", L"写入文件失败: ", L"寫入檔案失敗: ")) + dst;
                if (SUCCEEDED(hrCom)) CoUninitialize();
                return false;
            }
            totalBytes += pf.data.size();
        }
    } else {
        std::stable_sort(stagedRelPaths.begin(), stagedRelPaths.end(), [](const std::wstring& a, const std::wstring& b) {
            return InstallFilePriority(a) < InstallFilePriority(b);
        });
        for (size_t i = 0; i < stagedRelPaths.size(); ++i) {
            const auto& rel = stagedRelPaths[i];
            int pct = 25 + static_cast<int>((i * 45) / std::max<size_t>(1, stagedRelPaths.size()));
            if (i % 4 == 0 || i + 1 == stagedRelPaths.size()) {
                emit(pct, std::wstring(L5(L"파일 설치 중: ", L"Installing: ", L"ファイルをインストール中: ", L"正在安装文件: ", L"正在安裝檔案: ")) + rel);
            }
            const std::wstring src = opts.stageDir + L"\\" + rel;
            const std::wstring dst = installDir + L"\\" + rel;
            const int prio = InstallFilePriority(rel);
            if (prio == 0) {
                backupCoreBeforeReplace(dst, i);
            }
            bool ok = CopyFileHotSwapSafe(src, dst);
            if (!ok) {
                Sleep(300);
                ok = CopyFileHotSwapSafe(src, dst);
            }
            if (!ok) {
                const DWORD errCode = GetLastError();
                if (IsOptionalWow64CompanionFile(rel)) {
                    anyOptionalWow64Skipped = true;
                    LogRenderFailure(
                        DiagLevel::Warn, L"SETUP", L"av_blocked_optional_wow64", L"PerformSystemInstall",
                        L"Optional 32-bit companion skipped during install (possibly blocked by AV): " + rel,
                        errCode, 0, 0, nullptr, nullptr, true);
                    continue;
                }
                rollbackAll();
                outErr = std::wstring(L5(L"파일 복사에 실패했습니다: ", L"Failed to copy file: ", L"ファイルのコピーに失敗しました: ", L"复制文件失败: ", L"複製檔案失敗: ")) + dst;
                if (SUCCEEDED(hrCom)) CoUninitialize();
                return false;
            }
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (GetFileAttributesExW(dst.c_str(), GetFileExInfoStandard, &fad)) {
                totalBytes += (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            }
        }
    }
    cleanupBackupsOnSuccess();
    // Clear stale pre-upgrade error logs so resolved errors from an earlier version do not
    // immediately flash a false alert after a clean upgrade.
    if (isUpgradeFlow && !anyOptionalWow64Skipped) {
        const std::wstring errLogPath = GetSaeotDataDir() + L"\\logs\\saeot_errors.jsonl";
        DeleteFileW(errLogPath.c_str());
    }

    // Copy saeot_setup.exe bootstrapper into installDir so Windows Settings -> Installed Apps can uninstall cleanly
    std::wstring setupSrc = opts.setupExePath;
    if (setupSrc.empty()) {
        wchar_t selfPath[MAX_PATH * 2]{};
        if (GetModuleFileNameW(nullptr, selfPath, _countof(selfPath)) > 0) {
            setupSrc = selfPath;
        }
    }
    if (!setupSrc.empty() && GetFileAttributesW(setupSrc.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring dstSetup = installDir + L"\\saeot_setup.exe";
        if (_wcsicmp(setupSrc.c_str(), dstSetup.c_str()) != 0) {
            CopyFileHotSwapSafe(setupSrc, dstSetup);
        }
    }

    emit(74, L5(L"AppContainer / LPAC 및 프로그램 데이터 권한 설정 중...", L"Configuring AppContainer/LPAC and data ACLs...", L"AppContainer / LPAC およびデータアクセス権を設定中...", L"正在配置 AppContainer/LPAC 与数据目录权限...", L"正在設定 AppContainer / LPAC 與資料目錄權限..."));
    GrantAppContainerReadExecuteAcl(installDir);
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

    emit(84, L5(L"시스템 설치 경로, PATH 및 시작 메뉴 등록 중...", L"Registering system install metadata, PATH & shortcut...", L"インストール情報・PATH・スタートメニューを登録中...", L"正在注册系统安装信息、PATH 与开始菜单快捷方式...", L"正在登錄系統安裝資訊、PATH 與開始功能表捷徑..."));
    RegisterSystemInstallMetadata(installDir, totalBytes);
    UpdateMachinePath(installDir, true);
    CreateStartMenuShortcut(installDir);
    EnsureSaeotDataDirectoryAcls();

    // First-time installation defaults: Minimal Corner Arrow (all sizes) + Mini Monochrome Shield (all sizes).
    // Upgrades and preserved system_settings.ini files are never overwritten.
    if (!isUpgradeFlow && !HasSavedSystemIconSettings()) {
        InitializeFirstInstallSystemIconsIfNeeded(/*applyToRegistry=*/true);
    }

    // Interactive SetupWindow displays its own post-install/update restart recommendation dialog,
    // so only persist PendingUpgradeReport for silent in-app /UPGRADE-UI upgrades to prevent
    // duplicate overlapping dialogs when saeot_tray.exe starts right after setup finishes.
    if (opts.upgradeUi && upgradeReport.valid && !opts.upgradeCli) {
        SavePendingUpgradeReport(upgradeReport);
    } else {
        DeleteFileW(GetPendingUpgradeReportPath().c_str());
    }

    if (outInfo) {
        outInfo->isUpgrade        = isUpgradeFlow;
        outInfo->fromVersion      = prevInstalledVer;
        outInfo->toVersion        = kAppVersionW;
        outInfo->preUpgradeHooked = upgradeReport.preUpgradeHooked;
    }

    if (!opts.noStart) {
        emit(92, L5(L"saeot_cli install로 자동 시작 등록 및 엔진 시작 중...", L"Registering startup tasks & starting engine via saeot_cli install...", L"saeot_cli install で自動起動を登録してエンジンを起動中...", L"正在通过 saeot_cli install 注册开机自启并启动引擎...", L"正在透過 saeot_cli install 登錄開機自動啟動並啟動引擎..."));
        std::wstring cliPath = installDir + L"\\saeot_cli.exe";
        if (GetFileAttributesW(cliPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            RunHiddenProcess(L"\"" + cliPath + L"\" install", 25000);
        }
    }

    emit(100, std::wstring(L5(L"설치 완료: ", L"Installation complete: ", L"インストール完了: ", L"安装完成: ", L"安裝完成: ")) + installDir);
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return true;
}

bool PerformSystemUninstall(
    const SetupOptions& opts,
    bool korean,
    const SetupProgressCallback& onProgress,
    std::wstring& outErr,
    UninstallCleanupReport* outReport)
{
    auto emit = [&](int pct, const std::wstring& msg) {
        if (onProgress) onProgress(pct, msg);
    };

    const bool deleteUserSettings = ResolveDeleteUserSettingsOnUninstall(opts);
    const SaeotInstallStatus inst = QuerySaeotInstallStatus(0);
    std::wstring installDir = !opts.installDir.empty()
        ? opts.installDir
        : (inst.hasOfficialInstallRecord ? inst.registeredInstallDir : GetExecutableDirectory());
    installDir = NormalizeDirectoryPathW(installDir);

    auto L5 = [&](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return SetupL5(korean, ko, en, ja, zhCn, zhTw);
    };

    emit(15, L5(
        L"엔진 중지, 예약 작업 삭제 및 Windows 순정 복원 중...",
        L"Stopping engine, removing tasks & restoring native Windows fonts...",
        L"エンジン停止・スケジュールタスク削除および Windows 標準フォントへ復元中...",
        L"正在停止引擎、删除计划任务并恢复 Windows 原生字体...",
        L"正在停止引擎、移除排程工作並還原 Windows 預設字型..."));
    // Execute ALL engine stop, scheduled-task deletion, cache cleanup, and native OS restore
    // directly in-process! NEVER invoke an older installed `installDir\saeot_cli.exe uninstall`,
    // whose legacy `taskkill /F /IM saeot_tray.exe` killed the running WinUI 3 uninstall wizard
    // (`saeot_tray.exe --setup-wizard --uninstall`) itself at 15% before anything was removed!
    {
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.TriggerEmergencyKill();
        }
    }
    StopExistingSaeotProcessesExceptSelf();
    UnregisterSaeotScheduledTasks();
    RunHiddenProcess(L"schtasks /Delete /F /TN \"saeot\\SaeotService\"", 5000);
    RunHiddenProcess(L"schtasks /Delete /F /TN \"saeot\\SaeotTray\"", 5000);
    RunHiddenProcess(L"schtasks /Delete /F /TN \"WinFont\\WinFontService\"", 5000);
    RunHiddenProcess(L"schtasks /Delete /F /TN \"WinFont\\WinFontTray\"", 5000);

    ClearEbdtMirrorCache();
    ClearUnhintedGaspCache();
    NativeRegistryGuard::RestoreNativeWindowsSettings();
    RestoreNativeShellIcons();
    BroadcastSystemFontRefresh();

    emit(48, L5(
        L"레지스트리, PATH 및 시작 메뉴 항목 정리 중...",
        L"Removing registry entries, PATH & Start Menu shortcuts...",
        L"レジストリ・PATH・スタートメニュー項目を削除中...",
        L"正在清理注册表、PATH 与开始菜单快捷方式...",
        L"正在清理登錄檔、PATH 與開始功能表捷徑..."));
    RemoveSystemInstallMetadata(installDir);

    emit(66, deleteUserSettings
        ? L5(L"캐시, 로그 및 사용자 설정 폴더 정리 중...",
             L"Removing caches, logs & user settings folders...",
             L"キャッシュ・ログ・ユーザー設定フォルダーを削除中...",
             L"正在删除缓存、日志与用户配置目录...",
             L"正在刪除快取、記錄檔與使用者設定資料夾...")
        : L5(L"캐시 및 임시 파일 정리 중 (사용자 설정 파일 보존)...",
             L"Removing caches & temp files (preserving user settings)...",
             L"キャッシュと一時ファイルを削除中（ユーザー設定は保持）...",
             L"正在清理缓存与临时文件（保留用户配置文件）...",
             L"正在清理快取與暫存檔案（保留使用者設定檔）..."));
    bool dataLocked = false;
    {
        wchar_t tmpBuf[MAX_PATH]{};
        DWORD tn = GetTempPathW(_countof(tmpBuf), tmpBuf);
        std::wstring tempUpgradeDir = (tn > 0 && tn < _countof(tmpBuf))
            ? (NormalizeDirectoryPathW(tmpBuf) + L"\\saeot-upgrade")
            : L"";
        CleanupSaeotUserDataDirectories(
            GetSaeotDataDir(),
            GetSaeotUserDataDir(),
            tempUpgradeDir,
            deleteUserSettings,
            &dataLocked);
    }

    emit(84, L5(L"설치된 프로그램 파일 제거 중...", L"Removing installed program files...", L"インストール済みプログラムファイルを削除中...", L"正在删除已安装的程序文件...", L"正在移除已安裝的程式檔案..."));
    bool installLocked = false;
    bool hasSetupExeInInstallDir = false;
    if (installDir.size() >= 4) {
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((installDir + L"\\*").c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                std::wstring p = installDir + L"\\" + fd.cFileName;
                if (_wcsicmp(fd.cFileName, L"saeot_setup.exe") == 0) {
                    // May be locked by the parent bootstrapper waiting for this wizard to close.
                    // Try immediate delete (succeeds when uninstalled from an external setup EXE);
                    // otherwise parent saeot_setup.exe deletes it right after exit, plus reboot safety net!
                    SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                    if (!DeleteFileW(p.c_str())) {
                        hasSetupExeInInstallDir = true;
                        MoveFileExW(p.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                    }
                    continue;
                }
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                    DeleteDirectoryRecursiveTracked(p, installLocked);
                } else {
                    SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                    if (!DeleteFileW(p.c_str())) {
                        DWORD err = GetLastError();
                        if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                            MoveFileExW(p.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                            installLocked = true;
                        }
                    }
                }
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }

        // Remove installDir immediately if empty; otherwise schedule FIFO reboot removal AFTER locked files!
        if (!RemoveDirectoryW(installDir.c_str())) {
            DWORD err = GetLastError();
            if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                MoveFileExW(installDir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                // Only flag rebootRecommended if something OTHER than saeot_setup.exe was locked
                // (saeot_setup.exe itself is removed ~1.5s after exit by parent SchedulePostExitUninstallCleanup).
                if (!hasSetupExeInInstallDir) {
                    installLocked = true;
                }
            }
        }
    }

    if (outReport) {
        outReport->deletedUserSettings = deleteUserSettings;
        outReport->anyFileLocked       = dataLocked || installLocked;
        outReport->rebootRecommended   = dataLocked || installLocked;
    }

    emit(100, deleteUserSettings
        ? L5(L"새옷 (saeot) 및 사용자 설정 제거와 Windows 순정 복원이 완료되었습니다.",
             L"saeot and user settings have been removed and native Windows rendering restored.",
             L"saeot とユーザー設定のアンインストール、および Windows 標準レンダリングへの復元が完了しました。",
             L"已彻底卸载 saeot 及用户设置，并恢复 Windows 原生字体渲染。",
             L"已徹底解除安裝 saeot 與使用者設定，並還原 Windows 預設字型算繪。")
        : L5(L"새옷 (saeot) 제거 및 Windows 순정 복원이 완료되었습니다 (사용자 설정 보존).",
             L"saeot has been removed and native Windows rendering restored (user settings kept).",
             L"saeot のアンインストールおよび Windows 標準レンダリングへの復元が完了しました（ユーザー設定は保持）。",
             L"已卸载 saeot 并恢复 Windows 原生字体渲染（已保留用户设置）。",
             L"已解除安裝 saeot 並還原 Windows 預設字型算繪（已保留使用者設定）。"));
    (void)outErr;
    return true;
}

bool InitiateSystemRestart() {
    HANDLE hToken = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        TOKEN_PRIVILEGES tp{};
        if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), nullptr, nullptr);
        }
        CloseHandle(hToken);
    }

    if (ExitWindowsEx(
            EWX_REBOOT | EWX_FORCEIFHUNG,
            SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_MINOR_INSTALLATION | SHTDN_REASON_FLAG_PLANNED)) {
        return true;
    }

    DWORD exitCode = 1;
    return RunHiddenProcess(L"shutdown.exe /r /t 0 /d p:4:2", 5000, &exitCode) && exitCode == 0;
}

bool RestartExplorerShellGracefully() {
    return RefreshShellIconCache(/*restartExplorer=*/true, nullptr);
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

} // namespace saeot::setup
