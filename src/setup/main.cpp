// saeot (새옷) Elevated Self-Extracting WinUI 3 Installer Bootstrapper
// - Embedded UAC requireAdministrator manifest (single elevation prompt for entire install/uninstall)
// - Self-extracting LZMS payload embedded in PE RCDATA #101 ("SAEZ" -> "SAEO")
// - Extracts staged Self-Contained WinUI 3 runtime + payload into %TEMP%\saeot-setup-<pid>\
//   and launches staged saeot_tray.exe --setup-wizard (inheriting Admin token, zero second UAC!)
// - Handles /TEST-VERIFY-PAYLOAD and Session-0 headless /S directly in-process
// - Handles /UNINSTALL by staging installed WinUI 3 files to %TEMP% so installDir is 100% removable
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include "setup_core.h"
#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"

#include <string>
#include <vector>

using namespace saeot;
using namespace saeot::setup;

namespace {

bool g_hasConsole = false;

void PrintConsoleW(const std::wstring& text) {
    if (!g_hasConsole || text.empty()) return;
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

std::wstring QuoteArg(const std::wstring& val) {
    std::wstring out = L"\"";
    out += val;
    if (!out.empty() && out.back() == L'\\') out.push_back(L'\\');
    out.push_back(L'"');
    return out;
}

std::wstring CreateUniqueTempStageDir(const wchar_t* prefix) {
    wchar_t tmpDir[MAX_PATH]{};
    DWORD n = GetTempPathW(_countof(tmpDir), tmpDir);
    if (n == 0 || n >= _countof(tmpDir)) return {};
    std::wstring dir = std::wstring(tmpDir) + prefix + L"-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" +
        std::to_wstring(GetTickCount64());
    CreateDirectoriesRecursive(dir);
    return dir;
}

bool LaunchAndWaitStagedWinUiWizard(
    const std::wstring& stageDir,
    const std::wstring& selfExePath,
    const SetupOptions& opts,
    DWORD& outExitCode)
{
    const std::wstring uiExe = stageDir + L"\\saeot_tray.exe";
    if (GetFileAttributesW(uiExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    std::wstring cmd = QuoteArg(uiExe) + L" --setup-wizard";
    cmd += L" --stage-dir=" + QuoteArg(stageDir);
    if (!selfExePath.empty()) {
        cmd += L" --setup-exe=" + QuoteArg(selfExePath);
    }
    if (!opts.installDir.empty()) {
        cmd += L" --dir=" + QuoteArg(opts.installDir);
    }
    if (opts.silent)     cmd += L" --silent";
    if (opts.uninstall)  cmd += L" --uninstall";
    if (opts.noStart)    cmd += L" --no-start";
    if (opts.upgradeUi)  cmd += L" --upgrade-ui";
    if (opts.upgradeCli) cmd += L" --upgrade-cli";
    if (opts.userDataPolicy == UninstallUserDataPolicy::Delete) cmd += L" --delete-settings";
    else if (opts.userDataPolicy == UninstallUserDataPolicy::Keep) cmd += L" --keep-settings";

    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(uiExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, stageDir.c_str(), &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    outExitCode = code;
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        g_hasConsole = true;
    } else if (GetStdHandle(STD_OUTPUT_HANDLE) != nullptr && GetStdHandle(STD_OUTPUT_HANDLE) != INVALID_HANDLE_VALUE) {
        g_hasConsole = true;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    i18n::Initialize();
    i18n::SetLanguage(LoadLanguageFromIni());
    const bool korean = (i18n::GetActiveLanguageCode() == L"ko");

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    SetupOptions opts = ParseSetupCommandLine(argc, argv);
    if (argv) LocalFree(argv);

    // 1. Self-test mode for CI & packaging verification
    if (opts.testVerifyPayload) {
        std::vector<PayloadFile> files;
        std::wstring err;
        bool ok = LoadEmbeddedPayload(nullptr, korean, files, err);
        if (ok) {
            PrintConsoleW(L"[OK] Embedded LZMS payload verified: " + std::to_wstring(files.size()) + L" files\n");
        } else {
            PrintConsoleW(L"[FAIL] " + err + L"\n");
        }
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return ok ? 0 : 1;
    }

    // 2. Single-instance setup lock (shared across elevated bootstrapper and any active setup run)
    bool setupAlreadyRunning = false;
    HANDLE hSetupMutex = CreateMediumIlMutex(kMutexSetupInstanceName, TRUE, &setupAlreadyRunning);
    if (hSetupMutex && setupAlreadyRunning) {
        PrintConsoleW(i18n::PickActive5(
            L"[안내] 이미 다른 새옷 설치 또는 제거 프로그램이 실행 중입니다.\n",
            L"[Busy] Another saeot Setup or Uninstall is already running.\n",
            L"[案内] 別の saeot インストーラーまたはアンインストーラーがすでに実行中です。\n",
            L"[提示] 另一个 saeot 安装或卸载程序已在运行。\n",
            L"[提示] 另一個 saeot 安裝或解除安裝程式已在執行中。\n"));
        if (!opts.silent) {
            MessageBoxW(nullptr,
                i18n::PickActive5(
                    L"이미 다른 새옷 (saeot) 설치 또는 제거 프로그램이 실행 중입니다.",
                    L"Another saeot installer or uninstaller is already running.",
                    L"別の saeot インストーラーまたはアンインストーラーがすでに実行中です。",
                    L"另一个 saeot 安装或卸载程序已在运行。",
                    L"另一個 saeot 安裝或解除安裝程式已在執行中。"),
                L"새옷 (saeot) Setup", MB_OK | MB_ICONINFORMATION);
        }
        CloseHandle(hSetupMutex);
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return opts.silent ? 1 : 0;
    }

    // Print Terms notice to attached console in silent mode
    if (opts.silent && !opts.uninstall) {
        PrintConsoleW(L"\n========================================================================\n");
        PrintConsoleW(std::wstring(i18n::PickActive5(
            L"  새옷 (saeot) v", L"  saeot v", L"  saeot v", L"  saeot v", L"  saeot v")) + kAppVersionW +
            i18n::PickActive5(
                L" — 조용한 설치 (사용자 약관 자동 동의)\n",
                L" — Silent Install (User Terms Auto-Accepted)\n",
                L" — サイレントインストール（利用規約自動同意）\n",
                L" — 静默安装（自动同意用户条款）\n",
                L" — 靜默安裝（已自動同意使用者條款）\n"));
        PrintConsoleW(L"========================================================================\n");
        PrintConsoleW(i18n::Tr("terms.body") + L"\n");
        PrintConsoleW(L"========================================================================\n");
        PrintConsoleW(std::wstring(i18n::PickActive5(
            L"  [자동 동의됨] 설치 경로: ",
            L"  [Auto-Accepted] Install Directory: ",
            L"  [自動同意] インストール先: ",
            L"  [已自动同意] 安装目录: ",
            L"  [已自動同意] 安裝目錄: ")) + opts.installDir + L"\n\n");
    }

    auto progressToConsole = [](int pct, const std::wstring& msg) {
        PrintConsoleW(L"  [" + std::to_wstring(pct) + L"%] " + msg + L"\n");
    };

    wchar_t selfPathBuf[MAX_PATH * 2]{};
    std::wstring selfExePath;
    if (GetModuleFileNameW(nullptr, selfPathBuf, _countof(selfPathBuf)) > 0) {
        selfExePath = selfPathBuf;
    }

    // 3. Session 0 headless silent execution (no interactive desktop available for WinUI 3)
    DWORD sessionId = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &sessionId);
    if (opts.silent && sessionId == 0) {
        std::wstring err;
        bool ok = opts.uninstall
            ? PerformSystemUninstall(opts, korean, progressToConsole, err)
            : PerformSystemInstall(opts, korean, progressToConsole, err);
        if (!ok && !err.empty()) PrintConsoleW(L"  [ERROR] " + err + L"\n");
        if (hSetupMutex) CloseHandle(hSetupMutex);
        if (SUCCEEDED(hrCom)) CoUninitialize();
        if (opts.uninstall && ok) {
            SchedulePostExitUninstallCleanup(selfExePath, opts.installDir);
        }
        return ok ? 0 : 1;
    }

    // 4. Stage WinUI 3 self-contained runtime + payload to %TEMP% and launch WinUI 3 Setup Wizard
    std::wstring stageDir;
    std::wstring stageErr;
    bool stagedOk = false;

    if (opts.uninstall) {
        const SaeotInstallStatus inst = QuerySaeotInstallStatus(0);
        const std::wstring srcDir = inst.hasOfficialInstallRecord
            ? inst.registeredInstallDir
            : GetExecutableDirectory();
        opts.installDir = NormalizeDirectoryPathW(srcDir);
        stageDir = CreateUniqueTempStageDir(L"saeot-uninst-ui");
        if (!stageDir.empty()) {
            stagedOk = CopyWinUiRuntimeForUninstallToDir(opts.installDir, stageDir, stageErr);
        }
    } else {
        stageDir = CreateUniqueTempStageDir(L"saeot-setup-ui");
        if (!stageDir.empty()) {
            stagedOk = ExtractWinUiRuntimePayloadToDir(nullptr, stageDir, korean, stageErr);
        }
    }

    DWORD exitCode = 1;
    bool launchedUi = false;
    if (stagedOk) {
        // Release single-instance lock only if the child owns its own? No — KEEP hSetupMutex held here
        // for the entire lifetime of the child WinUI 3 wizard so concurrent launches stay blocked!
        launchedUi = LaunchAndWaitStagedWinUiWizard(stageDir, selfExePath, opts, exitCode);
    }

    if (!stageDir.empty()) {
        // Give Windows a brief moment to release WinUI 3 DLL image mappings after the child wizard exits.
        for (int attempt = 0; attempt < 3; ++attempt) {
            DeleteDirectoryRecursiveBestEffort(stageDir);
            if (GetFileAttributesW(stageDir.c_str()) == INVALID_FILE_ATTRIBUTES) break;
            Sleep(200);
        }
    }

    // Fallback safety: if WinUI 3 wizard could not launch (e.g., stripped OS / broken partial install),
    // execute core setup directly in silent mode, or offer direct in-process uninstall in interactive mode.
    if (!launchedUi) {
        if (opts.silent) {
            std::wstring err;
            bool ok = opts.uninstall
                ? PerformSystemUninstall(opts, korean, progressToConsole, err)
                : PerformSystemInstall(opts, korean, progressToConsole, err);
            exitCode = ok ? 0 : 1;
            if (!ok && !err.empty()) PrintConsoleW(L"  [ERROR] " + err + L"\n");
        } else if (opts.uninstall) {
            std::wstring prompt = std::wstring(i18n::PickActive5(
                L"제거 마법사 UI를 시작하지 못했습니다. 새옷 (saeot)을 바로 제거하시겠습니까?\n\n설치 위치: ",
                L"The uninstall wizard UI could not start. Uninstall saeot directly now?\n\nInstall Location: ",
                L"アンインストールウィザード UI を起動できませんでした。今すぐ saeot を直接アンインストールしますか？\n\nインストール先: ",
                L"无法启动卸载向导界面。是否立即直接卸载 saeot？\n\n安装位置: ",
                L"無法啟動解除安裝精靈介面。是否立即直接解除安裝 saeot？\n\n安裝位置: ")) + opts.installDir;
            if (MessageBoxW(nullptr, prompt.c_str(), L"새옷 (saeot) Uninstall", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                if (opts.userDataPolicy == UninstallUserDataPolicy::Ask) {
                    opts.userDataPolicy = UninstallUserDataPolicy::Delete;
                }
                std::wstring err;
                UninstallCleanupReport rpt{};
                const bool ok = PerformSystemUninstall(opts, korean, progressToConsole, err, &rpt);
                exitCode = ok ? 0 : 1;
                MessageBoxW(nullptr,
                    ok ? i18n::PickActive5(
                             L"새옷 (saeot) 제거 및 Windows 순정 복원이 완료되었습니다.",
                             L"saeot has been uninstalled and native Windows rendering restored.",
                             L"saeot のアンインストールと Windows 標準設定への復元が完了しました。",
                             L"已完成 saeot 卸载并恢复 Windows 原生设置。",
                             L"已完成 saeot 解除安裝並還原 Windows 預設設定。")
                       : (err.empty() ? L"Uninstall failed." : err.c_str()),
                    L"새옷 (saeot) Uninstall",
                    MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
            } else {
                exitCode = 1;
            }
        } else {
            std::wstring msg = std::wstring(i18n::PickActive5(
                L"WinUI 3 설치 마법사를 시작하지 못했습니다.\n\n",
                L"Failed to launch the WinUI 3 Setup Wizard.\n\n",
                L"WinUI 3 セットアップウィザードの起動に失敗しました。\n\n",
                L"无法启动 WinUI 3 安装向导。\n\n",
                L"無法啟動 WinUI 3 安裝精靈。\n\n")) + stageErr;
            MessageBoxW(nullptr, msg.c_str(), L"새옷 (saeot) Setup", MB_OK | MB_ICONERROR);
            exitCode = 1;
        }
    }

    if (hSetupMutex) CloseHandle(hSetupMutex);
    if (SUCCEEDED(hrCom)) CoUninitialize();

    // After the WinUI 3 uninstall wizard closes and %TEMP% stageDir is removed, spawn detached
    // self-cleanup right before parent saeot_setup.exe terminates so saeot_setup.exe and empty
    // installDir are removed cleanly within ~1.5s without handle locks!
    if (opts.uninstall && exitCode == 0) {
        SchedulePostExitUninstallCleanup(selfExePath, opts.installDir);
    }
    return static_cast<int>(exitCode);
}
