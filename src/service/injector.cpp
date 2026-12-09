#include "injector.h"
#include "../common/saeot_config.h"
#include "../common/saeot_safety.h"

#include <tlhelp32.h>
#include <algorithm>
#include <cwctype>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace saeot::svc {

namespace {

constexpr int kSettledAttempt = 99;
constexpr int kMaxRetryAttempts = 4;

std::mutex g_injCacheMutex;
std::unordered_map<DWORD, int> g_pidAttempts;
std::unordered_set<DWORD> g_cigProtectedPids;

std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

bool IsMultiProcessRendererHost(const std::wstring& nameLower) {
    static const wchar_t* kMultiProcHosts[] = {
        L"msedge.exe",
        L"msedge_proxy.exe",
        L"msedgewebview2.exe",
        L"chrome.exe",
        L"chrome_proxy.exe",
        L"chromium.exe",
        L"thorium.exe",
        L"comet.exe",
        L"dia.exe",
        L"brave.exe",
        L"opera.exe",
        L"vivaldi.exe",
        L"whale.exe",
        L"arc.exe",
        L"firefox.exe",
        L"code.exe",
        L"code - insiders.exe",
        L"cursor.exe",
        L"electron.exe",
        L"discord.exe",
        L"slack.exe",
        L"notion.exe",
        L"obsidian.exe",
        L"teams.exe",
        L"ms-teams.exe",
        L"spotify.exe",
        L"qtwebengineprocess.exe",
        L"jcef_helper.exe",
        L"obs-browser-page.exe",
        L"steamwebhelper.exe",
        L"cefclient.exe",
        L"cefsimple.exe",
        L"nw.exe",
        L"webviewhost.exe"
    };
    for (const wchar_t* h : kMultiProcHosts) {
        if (nameLower == h) return true;
    }
    return false;
}

// Chromium/Edge/Electron/QtWebEngine/CEF hosts that commonly spawn background/tab child processes without
// their own visible top-level window (Startup Boost, embedded WebView2, QtWebEngine, JCEF, PWA proxies).
// CIG-protected renderer children are skipped safely by HasCodeIntegrityGuard().
bool IsProactiveChromiumHost(const std::wstring& nameLower) {
    static const wchar_t* kProactiveHosts[] = {
        L"msedge.exe",
        L"msedgewebview2.exe",
        L"msedge_proxy.exe",
        L"chrome.exe",
        L"chrome_proxy.exe",
        L"chromium.exe",
        L"thorium.exe",
        L"comet.exe",
        L"dia.exe",
        L"brave.exe",
        L"opera.exe",
        L"vivaldi.exe",
        L"whale.exe",
        L"arc.exe",
        L"electron.exe",
        L"code.exe",
        L"code - insiders.exe",
        L"cursor.exe",
        L"discord.exe",
        L"slack.exe",
        L"notion.exe",
        L"obsidian.exe",
        L"teams.exe",
        L"ms-teams.exe",
        L"spotify.exe",
        L"qtwebengineprocess.exe",
        L"jcef_helper.exe",
        L"obs-browser-page.exe",
        L"steamwebhelper.exe",
        L"cefclient.exe",
        L"cefsimple.exe",
        L"nw.exe",
        L"webviewhost.exe"
    };
    for (const wchar_t* h : kProactiveHosts) {
        if (nameLower == h) return true;
    }
    return false;
}

// Checks whether a child process spawned by an active GUI app has loaded any GUI/font rendering
// framework DLL (Qt, DirectWrite, Direct2D, GDI+, CEF, WPF) so headless renderer helpers are
// discovered automatically while pure CLI tools remain untouched!
bool HasGuiOrFontRenderingModuleLoaded(DWORD pid) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;

    static const wchar_t* kGuiModules[] = {
        L"dwrite.dll",
        L"d2d1.dll",
        L"gdiplus.dll",
        L"qt5gui.dll",
        L"qt6gui.dll",
        L"qt5webenginecore.dll",
        L"qt6webenginecore.dll",
        L"libcef.dll",
        L"wpfgfx_v0400.dll",
        L"wpfgfx_cor3.dll"
    };

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(snap, &me)) {
        do {
            std::wstring modLower = ToLower(me.szModule);
            for (const wchar_t* m : kGuiModules) {
                if (modLower == m) {
                    found = true;
                    break;
                }
            }
        } while (!found && Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

bool IsWindows11ShellUiHost(const std::wstring& nameLower) {
    static const wchar_t* kShellHosts[] = {
        L"explorer.exe",
        L"startmenuexperiencehost.exe",
        L"shellexperiencehost.exe",
        L"searchhost.exe",
        L"textinputhost.exe",
        L"widgets.exe",
        L"systemsettings.exe",
        L"notepad.exe",
        L"windowsterminal.exe"
    };
    for (const wchar_t* h : kShellHosts) {
        if (nameLower == h) return true;
    }
    return false;
}

bool GetProcessImageNameLower(DWORD pid, std::wstring& outNameLower) {
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return false;
    wchar_t path[MAX_PATH * 2]{};
    DWORD len = _countof(path);
    bool ok = (QueryFullProcessImageNameW(hProc, 0, path, &len) != FALSE && len > 0);
    CloseHandle(hProc);
    if (!ok) return false;

    std::wstring full(path, len);
    size_t pos = full.find_last_of(L"\\/");
    outNameLower = ToLower(pos == std::wstring::npos ? full : full.substr(pos + 1));
    return true;
}

bool InvokeHelper32Inject(const std::wstring& helper32Path, DWORD pid, const std::wstring& hook32Path) {
    if (GetFileAttributesW(helper32Path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    std::wstring cmd = L"\"" + helper32Path + L"\" --inject " + std::to_wstring(pid) + L" \"" + hook32Path + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 2500);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return exitCode == 0;
}

bool HasCodeIntegrityGuard(HANDLE hProcess) {
    using FnGetProcessMitigationPolicy = BOOL(WINAPI*)(HANDLE, PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
    static auto pGetPolicy = reinterpret_cast<FnGetProcessMitigationPolicy>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcessMitigationPolicy"));
    if (!pGetPolicy) return false;

    PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY sig{};
    if (pGetPolicy(hProcess, ProcessSignaturePolicy, &sig, sizeof(sig))) {
        return (sig.MicrosoftSignedOnly != 0) || (sig.StoreSignedOnly != 0);
    }
    return false;
}

void TryInjectSinglePid(
    DWORD pid,
    const std::wstring& nameLower,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    if (pid <= 4 || pid == GetCurrentProcessId()) return;

    {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        auto it = g_pidAttempts.find(pid);
        if (it != g_pidAttempts.end() && it->second >= kMaxRetryAttempts) return;
        g_pidAttempts[pid] = (it == g_pidAttempts.end()) ? 1 : (it->second + 1);
    }

    auto markSettled = [&](bool isCig) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        g_pidAttempts[pid] = kSettledAttempt;
        if (isCig) g_cigProtectedPids.insert(pid);
    };

    if (IsProcessExcluded(nameLower, userExclusions)) {
        markSettled(false);
        return;
    }

    DWORD procSession = 0;
    if (!ProcessIdToSessionId(pid, &procSession) || procSession == 0) {
        markSettled(false);
        return;
    }

    HANDLE hQuery = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hQuery) return;

    // Never attempt unsigned DLL injection into Code Integrity Guard (CIG) processes
    // (e.g., Chrome/Edge renderer processes with MicrosoftSignedOnly enabled).
    // Avoiding CIG rejections prevents STATUS_INVALID_IMAGE_HASH ("Aw, Snap!") instability;
    // those renderers receive macOS-calibrated contrast/gamma via Avalon.Graphics + Browser IPC!
    if (HasCodeIntegrityGuard(hQuery)) {
        CloseHandle(hQuery);
        markSettled(true);
        return;
    }

    bool isWow64 = false;
    bool archOk = IsProcessWow64(hQuery, isWow64);
    CloseHandle(hQuery);
    if (!archOk) return;

    bool injectedOrLoaded = false;
    if (isWow64) {
        if (IsModuleLoadedInProcess(pid, L"saeot_hook32.dll")) {
            injectedOrLoaded = true;
        } else {
            injectedOrLoaded = InvokeHelper32Inject(helper32Path, pid, hook32Path);
        }
    } else {
        size_t sl = hook64Path.find_last_of(L"\\/");
        std::wstring nativeDllName = (sl == std::wstring::npos) ? hook64Path : hook64Path.substr(sl + 1);
        if (IsModuleLoadedInProcess(pid, nativeDllName.c_str())) {
            injectedOrLoaded = true;
        } else {
            injectedOrLoaded = InjectDllSameArch(pid, hook64Path);
        }
    }

    if (injectedOrLoaded) {
        markSettled(false);
    }
}

struct WindowPidCollector {
    std::unordered_set<DWORD> pids;
};

BOOL CALLBACK CollectChildUwpPids(HWND hwnd, LPARAM lParam) {
    auto* col = reinterpret_cast<WindowPidCollector*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid > 4) col->pids.insert(pid);
    return TRUE;
}

BOOL CALLBACK CollectTopGuiPids(HWND hwnd, LPARAM lParam) {
    if (!IsWindowVisible(hwnd)) return TRUE;
    auto* col = reinterpret_cast<WindowPidCollector*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid > 4) {
        col->pids.insert(pid);
        // For UWP / WinUI 3 apps hosted inside ApplicationFrameHost, discover hosted CoreWindow PIDs too!
        wchar_t cls[64]{};
        if (GetClassNameW(hwnd, cls, _countof(cls)) > 0 && wcscmp(cls, L"ApplicationFrameWindow") == 0) {
            EnumChildWindows(hwnd, CollectChildUwpPids, lParam);
        }
    }
    return TRUE;
}

} // namespace

bool IsProcessWow64(HANDLE hProcess, bool& outIsWow64) {
    outIsWow64 = false;
    using FnIsWow64Process2 = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    static auto pIsWow64Process2 = reinterpret_cast<FnIsWow64Process2>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));

    if (pIsWow64Process2) {
        USHORT procMachine = IMAGE_FILE_MACHINE_UNKNOWN;
        USHORT nativeMachine = IMAGE_FILE_MACHINE_UNKNOWN;
        if (pIsWow64Process2(hProcess, &procMachine, &nativeMachine)) {
            outIsWow64 = (procMachine != IMAGE_FILE_MACHINE_UNKNOWN);
            return true;
        }
    }

    BOOL wow64 = FALSE;
    if (IsWow64Process(hProcess, &wow64)) {
        outIsWow64 = (wow64 != FALSE);
        return true;
    }
    return false;
}

bool IsModuleLoadedInProcess(DWORD pid, const wchar_t* moduleFileName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;

    std::wstring target = ToLower(moduleFileName);
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(snap, &me)) {
        do {
            if (ToLower(me.szModule) == target) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

bool InjectDllSameArch(DWORD pid, const std::wstring& dllFullPath) {
    if (pid == 0 || pid == GetCurrentProcessId()) return false;
    if (GetFileAttributesW(dllFullPath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    HANDLE hProc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE, pid);
    if (!hProc) {
        return false; // Protected (PPL) or elevated process we cannot open -> skip silently
    }

    const size_t bytes = (dllFullPath.size() + 1) * sizeof(wchar_t);
    LPVOID remoteMem = VirtualAllocEx(hProc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        CloseHandle(hProc);
        return false;
    }

    bool ok = false;
    bool safeToFreeRemote = true;
    if (WriteProcessMemory(hProc, remoteMem, dllFullPath.c_str(), bytes, nullptr)) {
        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        auto pLoadLibraryW = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(hK32, "LoadLibraryW"));
        if (pLoadLibraryW) {
            HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, pLoadLibraryW, remoteMem, 0, nullptr);
            if (hThread) {
                // Heavy Qt/QtWebEngine/Electron/IDE processes (e.g. P4V loading Qt6WebEngineCore.dll)
                // can hold the OS loader lock for 1.5~3s during startup. Wait generously, and NEVER free
                // remoteMem if WaitForSingleObject times out (otherwise LoadLibraryW would fault reading it!).
                DWORD waitRes = WaitForSingleObject(hThread, 3500);
                if (waitRes == WAIT_OBJECT_0) {
                    size_t sl = dllFullPath.find_last_of(L"\\/");
                    std::wstring dllName = (sl == std::wstring::npos) ? dllFullPath : dllFullPath.substr(sl + 1);
                    DWORD exitCode = 0;
                    GetExitCodeThread(hThread, &exitCode);
                    ok = (exitCode != 0) || IsModuleLoadedInProcess(pid, dllName.c_str());
                } else {
                    // Remote LoadLibraryW is still running behind the loader lock: keep remoteMem valid
                    // and return false so the next reconciliation sweep checks IsModuleLoadedInProcess().
                    safeToFreeRemote = false;
                    ok = false;
                }
                CloseHandle(hThread);
            }
        }
    }

    if (safeToFreeRemote) {
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
    }
    CloseHandle(hProc);
    return ok;
}

void ResetInjectorCache() {
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    g_pidAttempts.clear();
    g_cigProtectedPids.clear();
}

bool IsChromiumProcessByPid(DWORD pid) {
    std::wstring nameLower;
    return GetProcessImageNameLower(pid, nameLower) && IsProactiveChromiumHost(nameLower);
}

bool IsPidSettled(DWORD pid) {
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    auto it = g_pidAttempts.find(pid);
    return it != g_pidAttempts.end() && it->second >= kMaxRetryAttempts;
}

LONG GetActiveCigProtectedCount() {
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    return static_cast<LONG>(g_cigProtectedPids.size());
}

void InjectGuiProcessByPid(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    if (pid <= 4 || pid == GetCurrentProcessId()) return;

    std::wstring nameLower;
    if (!GetProcessImageNameLower(pid, nameLower)) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        g_pidAttempts[pid] = kSettledAttempt;
        return;
    }

    TryInjectSinglePid(pid, nameLower, hook64Path, helper32Path, hook32Path, userExclusions);

    // Discover sibling renderers (same exe name for multi-process browsers/Electron) AND direct GUI/WebEngine
    // child processes (e.g. p4v.exe -> QtWebEngineProcess.exe, JetBrains -> jcef_helper.exe)!
    const bool scanSiblings = IsMultiProcessRendererHost(nameLower);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.th32ProcessID <= 4 || pe.th32ProcessID == pid || pe.th32ProcessID == GetCurrentProcessId()) {
                    continue;
                }
                std::wstring otherName = ToLower(pe.szExeFile);
                if (IsProcessExcluded(otherName, userExclusions)) continue;

                const bool isSameMultiProc = scanSiblings && (otherName == nameLower);
                const bool isDirectChild   = (pe.th32ParentProcessID == pid);
                if (isSameMultiProc ||
                    (isDirectChild && !IsPidSettled(pe.th32ProcessID) &&
                     (IsProactiveChromiumHost(otherName) || HasGuiOrFontRenderingModuleLoaded(pe.th32ProcessID)))) {
                    TryInjectSinglePid(pe.th32ProcessID, otherName, hook64Path, helper32Path, hook32Path, userExclusions);
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
}

void ScanAndInjectChromiumSiblings(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    std::unordered_set<DWORD> alivePids;
    std::vector<std::pair<DWORD, std::wstring>> targets;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            DWORD pid = pe.th32ProcessID;
            alivePids.insert(pid);
            if (pid <= 4 || pid == GetCurrentProcessId()) continue;
            std::wstring nameLower = ToLower(pe.szExeFile);
            if (IsProactiveChromiumHost(nameLower) && !IsProcessExcluded(nameLower, userExclusions)) {
                targets.emplace_back(pid, std::move(nameLower));
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    for (const auto& t : targets) {
        TryInjectSinglePid(t.first, t.second, hook64Path, helper32Path, hook32Path, userExclusions);
    }

    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    for (auto it = g_pidAttempts.begin(); it != g_pidAttempts.end(); ) {
        if (alivePids.find(it->first) == alivePids.end()) {
            it = g_pidAttempts.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = g_cigProtectedPids.begin(); it != g_cigProtectedPids.end(); ) {
        if (alivePids.find(*it) == alivePids.end()) {
            it = g_cigProtectedPids.erase(it);
        } else {
            ++it;
        }
    }
}

void ScanAndInjectDesktopProcesses(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    // 1. Collect PIDs of all currently visible GUI top-level windows (+ UWP hosted CoreWindows)
    WindowPidCollector col;
    EnumWindows(CollectTopGuiPids, reinterpret_cast<LPARAM>(&col));

    // 2. Single lightweight process snapshot:
    //    - Inject every GUI window PID
    //    - Inject Windows 11 shell UI hosts (Explorer, StartMenu, Search, Settings, Notepad, Terminal)
    //    - Inject sibling renderer processes of active multi-process GUI browsers/Electron apps
    //    - Prune exited PIDs from g_attemptedPids
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    std::unordered_set<DWORD> alivePids;
    std::unordered_set<std::wstring> activeMultiProcNames;
    struct Candidate {
        DWORD pid;
        DWORD parentPid;
        std::wstring nameLower;
    };
    std::vector<Candidate> allDesktopProcs;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            DWORD pid = pe.th32ProcessID;
            alivePids.insert(pid);
            if (pid <= 4 || pid == GetCurrentProcessId()) continue;

            std::wstring nameLower = ToLower(pe.szExeFile);
            if (IsProcessExcluded(nameLower, userExclusions)) continue;

            if (col.pids.count(pid)) {
                if (IsMultiProcessRendererHost(nameLower)) {
                    activeMultiProcNames.insert(nameLower);
                }
                allDesktopProcs.push_back({ pid, pe.th32ParentProcessID, std::move(nameLower) });
            } else if (IsWindows11ShellUiHost(nameLower) ||
                       IsMultiProcessRendererHost(nameLower) ||
                       col.pids.count(pe.th32ParentProcessID)) {
                allDesktopProcs.push_back({ pid, pe.th32ParentProcessID, std::move(nameLower) });
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    for (const auto& c : allDesktopProcs) {
        const bool isGuiOrKnown =
            col.pids.count(c.pid) ||
            IsWindows11ShellUiHost(c.nameLower) ||
            IsProactiveChromiumHost(c.nameLower) ||
            activeMultiProcNames.count(c.nameLower);
        const bool isGuiChildRenderer =
            !isGuiOrKnown && col.pids.count(c.parentPid) &&
            !IsPidSettled(c.pid) && HasGuiOrFontRenderingModuleLoaded(c.pid);

        if (isGuiOrKnown || isGuiChildRenderer) {
            TryInjectSinglePid(c.pid, c.nameLower, hook64Path, helper32Path, hook32Path, userExclusions);
        }
    }

    // Prune exited PIDs so recycled PIDs and CIG counts stay exact
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    for (auto it = g_pidAttempts.begin(); it != g_pidAttempts.end(); ) {
        if (alivePids.find(it->first) == alivePids.end()) {
            it = g_pidAttempts.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = g_cigProtectedPids.begin(); it != g_cigProtectedPids.end(); ) {
        if (alivePids.find(*it) == alivePids.end()) {
            it = g_cigProtectedPids.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace saeot::svc
