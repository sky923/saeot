#include "psreadline_hook.h"
#include "hook_state.h"
#include "saeot_hook_api.h"
#include "../common/saeot_psreadline_compat.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <vector>

namespace saeot::hook {

namespace {

using FnSetConsoleCursorInfo      = BOOL(WINAPI*)(HANDLE, const CONSOLE_CURSOR_INFO*);
using FnSetConsoleCursorPosition  = BOOL(WINAPI*)(HANDLE, COORD);
using FnGetConsoleScreenBufferInfo = BOOL(WINAPI*)(HANDLE, PCONSOLE_SCREEN_BUFFER_INFO);
using FnWriteConsoleW             = BOOL(WINAPI*)(HANDLE, const VOID*, DWORD, LPDWORD, LPVOID);
using FnWriteFile                 = BOOL(WINAPI*)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED);
using FnK32GetMappedFileNameW     = DWORD(WINAPI*)(HANDLE, LPVOID, LPWSTR, DWORD);

static void* g_tgtSetCursorInfo      = nullptr;
static void* g_tgtSetCursorPos       = nullptr;
static void* g_tgtGetCsbi            = nullptr;
static void* g_tgtWriteConsoleW      = nullptr;
static void* g_tgtWriteFile          = nullptr;

static FnSetConsoleCursorInfo       g_origSetCursorInfo = nullptr;
static FnSetConsoleCursorPosition   g_origSetCursorPos  = nullptr;
static FnGetConsoleScreenBufferInfo g_origGetCsbi       = nullptr;
static FnWriteConsoleW              g_origWriteConsoleW = nullptr;
static FnWriteFile                  g_origWriteFile     = nullptr;

static std::atomic<bool> g_psrlHooksInstalled{ false };
// -1 = unknown/not yet mapped, 0 = safe/upgraded PSReadLine (no-op), 1 = buggy PSReadLine 2.0.0 confirmed
static std::atomic<int>  g_buggyPsrl200State{ -1 };
static std::atomic<ULONGLONG> g_lastPsrlProbeTick{ 0 };

// Trivially-destructible synchronization & POD console state (zero static PE .tls / zero exit UAF)
static SRWLOCK g_psrlStateLock = SRWLOCK_INIT;

struct PsrlConsoleState {
    HANDLE hOut                     = nullptr;
    bool   inRenderPass             = false;
    bool   hasPromptAnchor          = false;
    COORD  promptAnchor             = { 0, 0 };
    SHORT  anchorBufWidth           = 0;
    bool   hasLastCursorAfterRender = false;
    COORD  lastCursorAfterRender    = { 0, 0 };
    bool   lastRemapActive          = false;
    COORD  lastRemapReal            = { 0, 0 };
    COORD  lastRemapBuggy           = { 0, 0 };
};
static PsrlConsoleState g_psrlState{};

static bool EndsWithInsensitiveW(const wchar_t* str, size_t strLen, const wchar_t* suffix) noexcept {
    if (!str || !suffix) return false;
    const size_t sfxLen = wcslen(suffix);
    if (strLen < sfxLen) return false;
    const wchar_t* tail = str + (strLen - sfxLen);
    for (size_t i = 0; i < sfxLen; ++i) {
        if (towlower(tail[i]) != towlower(suffix[i])) return false;
    }
    return true;
}

static int ScanMappedRegionForBuggyPsrl(const uint8_t* base, size_t size) noexcept {
    __try {
        return BufferContainsPsReadLine200WidthBug(base, size) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Scans mapped memory once (lazily upon first PSReadLine render pass) for Microsoft.PowerShell.PSReadLine.dll
// and verifies the exact 19-byte buggy IL sequence from Windows 11's built-in PSReadLine 2.0.0.
// Automatically returns false (permanent no-op) if PSReadLine 2.1+/2.4.5+ is loaded!
static bool IsBuggyPsReadLine200Loaded() noexcept {
    const int cached = g_buggyPsrl200State.load(std::memory_order_acquire);
    if (cached >= 0) return cached == 1;

    const ULONGLONG now = GetTickCount64();
    const ULONGLONG prevTick = g_lastPsrlProbeTick.load(std::memory_order_relaxed);
    if (prevTick != 0 && (now - prevTick) < 250ULL) {
        return false;
    }
    g_lastPsrlProbeTick.store(now, std::memory_order_relaxed);

    HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
    if (!hK32) return false;
    auto pGetMappedName = reinterpret_cast<FnK32GetMappedFileNameW>(
        GetProcAddress(hK32, "K32GetMappedFileNameW"));
    if (!pGetMappedName) return false;

    const HANDLE hSelf = GetCurrentProcess();
    uintptr_t addr = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    PVOID lastAllocBase = nullptr;
    bool  inPsrlAlloc   = false;
    bool  foundPsrlDll  = false;
    bool  foundBug      = false;

    while (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        const uintptr_t nextAddr = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (nextAddr <= addr) break;
        addr = nextAddr;

        if (mbi.State != MEM_COMMIT) continue;
        if (mbi.Type != MEM_IMAGE && mbi.Type != MEM_MAPPED) continue;

        if (mbi.AllocationBase != lastAllocBase) {
            lastAllocBase = mbi.AllocationBase;
            inPsrlAlloc   = false;
            wchar_t pathBuf[512]{};
            const DWORD nChars = pGetMappedName(hSelf, mbi.AllocationBase, pathBuf, _countof(pathBuf));
            if (nChars > 0 && nChars < _countof(pathBuf)) {
                if (EndsWithInsensitiveW(pathBuf, nChars, L"\\microsoft.powershell.psreadline.dll")) {
                    inPsrlAlloc  = true;
                    foundPsrlDll = true;
                }
            }
        }

        if (!inPsrlAlloc) continue;

        const DWORD prot = mbi.Protect & 0xFFu;
        const bool readable =
            (prot == PAGE_READONLY || prot == PAGE_READWRITE ||
             prot == PAGE_WRITECOPY || prot == PAGE_EXECUTE_READ ||
             prot == PAGE_EXECUTE_READWRITE || prot == PAGE_EXECUTE_WRITECOPY);
        if (!readable || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0u) continue;
        if (mbi.RegionSize < 19u || mbi.RegionSize > 4u * 1024u * 1024u) continue;

        if (ScanMappedRegionForBuggyPsrl(static_cast<const uint8_t*>(mbi.BaseAddress), mbi.RegionSize) == 1) {
            foundBug = true;
            break;
        }
    }

    if (foundBug) {
        g_buggyPsrl200State.store(1, std::memory_order_release);
        return true;
    }
    if (foundPsrlDll) {
        // Upgraded / patched PSReadLine detected -> permanently disable remapper!
        g_buggyPsrl200State.store(0, std::memory_order_release);
        return false;
    }
    return false;
}

static bool IsConsoleOutputHandle(HANDLE h) noexcept {
    if (!h || h == INVALID_HANDLE_VALUE) return false;
    DWORD mode = 0;
    return GetConsoleMode(h, &mode) != FALSE;
}

static BOOL WINAPI Hook_SetConsoleCursorInfo(HANDLE hConsoleOutput, const CONSOLE_CURSOR_INFO* lpConsoleCursorInfo) {
    if (IsHookProcessTerminating() || !g_origSetCursorInfo) {
        return g_origSetCursorInfo ? g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo) : FALSE;
    }
    const BOOL ok = g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo);
    if (!ok || !lpConsoleCursorInfo || !GetHookState().IsPsReadLineCompatActive()) {
        return ok;
    }
    LastErrorGuard errGuard;
    if (!IsBuggyPsReadLine200Loaded()) {
        return ok;
    }

    if (!lpConsoleCursorInfo->bVisible) {
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        const bool gotCsbi = (g_origGetCsbi && g_origGetCsbi(hConsoleOutput, &csbi));
        AcquireSRWLockExclusive(&g_psrlStateLock);
        if (g_psrlState.hOut != hConsoleOutput) {
            g_psrlState.hOut = hConsoleOutput;
            g_psrlState.hasPromptAnchor = false;
            g_psrlState.hasLastCursorAfterRender = false;
            g_psrlState.lastRemapActive = false;
        }
        g_psrlState.inRenderPass = true;
        if (gotCsbi) {
            if (g_psrlState.hasPromptAnchor &&
                (csbi.dwSize.X != g_psrlState.anchorBufWidth ||
                 csbi.dwCursorPosition.Y < g_psrlState.promptAnchor.Y ||
                 (g_psrlState.hasLastCursorAfterRender &&
                  csbi.dwCursorPosition.Y > g_psrlState.lastCursorAfterRender.Y))) {
                g_psrlState.hasPromptAnchor = false;
                g_psrlState.lastRemapActive = false;
            }
            if (!g_psrlState.hasPromptAnchor) {
                g_psrlState.promptAnchor    = csbi.dwCursorPosition;
                g_psrlState.anchorBufWidth  = csbi.dwSize.X;
                g_psrlState.hasPromptAnchor = true;
            }
        }
        ReleaseSRWLockExclusive(&g_psrlStateLock);
    } else {
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        const bool gotCsbi = (g_origGetCsbi && g_origGetCsbi(hConsoleOutput, &csbi));
        AcquireSRWLockExclusive(&g_psrlStateLock);
        if (g_psrlState.hOut == hConsoleOutput) {
            g_psrlState.inRenderPass = false;
            if (gotCsbi) {
                g_psrlState.lastCursorAfterRender    = csbi.dwCursorPosition;
                g_psrlState.hasLastCursorAfterRender = true;
            }
        }
        ReleaseSRWLockExclusive(&g_psrlStateLock);
    }
    return ok;
}

static void OnConsoleWriteActivity(HANDLE hOut, bool hasNewline) noexcept {
    AcquireSRWLockExclusive(&g_psrlStateLock);
    if (g_psrlState.hOut == hOut) {
        g_psrlState.lastRemapActive = false;
        if (hasNewline && !g_psrlState.inRenderPass) {
            g_psrlState.hasPromptAnchor = false;
            g_psrlState.hasLastCursorAfterRender = false;
        }
    }
    ReleaseSRWLockExclusive(&g_psrlStateLock);
}

static BOOL WINAPI Hook_WriteConsoleW(
    HANDLE hConsoleOutput,
    const VOID* lpBuffer,
    DWORD nNumberOfCharsToWrite,
    LPDWORD lpNumberOfCharsWritten,
    LPVOID lpReserved)
{
    if (IsHookProcessTerminating() || !g_origWriteConsoleW) {
        return g_origWriteConsoleW ? g_origWriteConsoleW(hConsoleOutput, lpBuffer, nNumberOfCharsToWrite, lpNumberOfCharsWritten, lpReserved) : FALSE;
    }
    const BOOL ok = g_origWriteConsoleW(hConsoleOutput, lpBuffer, nNumberOfCharsToWrite, lpNumberOfCharsWritten, lpReserved);
    if (ok && lpBuffer && nNumberOfCharsToWrite > 0 && g_buggyPsrl200State.load(std::memory_order_relaxed) == 1) {
        bool hasNl = false;
        const wchar_t* wbuf = static_cast<const wchar_t*>(lpBuffer);
        const DWORD scanLim = std::min<DWORD>(nNumberOfCharsToWrite, 4096u);
        for (DWORD i = 0; i < scanLim; ++i) {
            if (wbuf[i] == L'\n') { hasNl = true; break; }
        }
        OnConsoleWriteActivity(hConsoleOutput, hasNl);
    }
    return ok;
}

static BOOL WINAPI Hook_WriteFile(
    HANDLE hFile,
    LPCVOID lpBuffer,
    DWORD nNumberOfBytesToWrite,
    LPDWORD lpNumberOfBytesWritten,
    LPOVERLAPPED lpOverlapped)
{
    if (IsHookProcessTerminating() || !g_origWriteFile) {
        return g_origWriteFile ? g_origWriteFile(hFile, lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, lpOverlapped) : FALSE;
    }
    const BOOL ok = g_origWriteFile(hFile, lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, lpOverlapped);
    if (ok && lpBuffer && nNumberOfBytesToWrite > 0 && !lpOverlapped &&
        g_buggyPsrl200State.load(std::memory_order_relaxed) == 1) {
        bool isTrackedHandle = false;
        AcquireSRWLockShared(&g_psrlStateLock);
        isTrackedHandle = (g_psrlState.hOut == hFile);
        ReleaseSRWLockShared(&g_psrlStateLock);
        if (isTrackedHandle) {
            const uint8_t* bytes = static_cast<const uint8_t*>(lpBuffer);
            const DWORD scanLim = std::min<DWORD>(nNumberOfBytesToWrite, 4096u);
            const bool hasNl = (std::memchr(bytes, '\n', scanLim) != nullptr);
            OnConsoleWriteActivity(hFile, hasNl);
        }
    }
    return ok;
}

static BOOL WINAPI Hook_GetConsoleScreenBufferInfo(
    HANDLE hConsoleOutput,
    PCONSOLE_SCREEN_BUFFER_INFO lpConsoleScreenBufferInfo)
{
    if (IsHookProcessTerminating() || !g_origGetCsbi) {
        return g_origGetCsbi ? g_origGetCsbi(hConsoleOutput, lpConsoleScreenBufferInfo) : FALSE;
    }
    const BOOL ok = g_origGetCsbi(hConsoleOutput, lpConsoleScreenBufferInfo);
    if (!ok || !lpConsoleScreenBufferInfo || !GetHookState().IsPsReadLineCompatActive() ||
        g_buggyPsrl200State.load(std::memory_order_relaxed) != 1) {
        return ok;
    }
    // Preserve PSReadLine RecomputeInitialCoords() CursorTop consistency across soft-wrapped rows
    // where buggy 2-cell width wrapped onto row Y+1 while real 1-cell width stayed on row Y.
    AcquireSRWLockShared(&g_psrlStateLock);
    if (g_psrlState.lastRemapActive &&
        g_psrlState.hOut == hConsoleOutput &&
        g_psrlState.lastRemapReal.Y != g_psrlState.lastRemapBuggy.Y &&
        lpConsoleScreenBufferInfo->dwCursorPosition.X == g_psrlState.lastRemapReal.X &&
        lpConsoleScreenBufferInfo->dwCursorPosition.Y == g_psrlState.lastRemapReal.Y) {
        lpConsoleScreenBufferInfo->dwCursorPosition.Y = g_psrlState.lastRemapBuggy.Y;
    }
    ReleaseSRWLockShared(&g_psrlStateLock);
    return ok;
}

static BOOL WINAPI Hook_SetConsoleCursorPosition(HANDLE hConsoleOutput, COORD dwCursorPosition) {
    if (IsHookProcessTerminating() || !g_origSetCursorPos) {
        return g_origSetCursorPos ? g_origSetCursorPos(hConsoleOutput, dwCursorPosition) : FALSE;
    }
    if (!GetHookState().IsPsReadLineCompatActive() || g_buggyPsrl200State.load(std::memory_order_acquire) != 1) {
        return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
    }

    COORD mappedPos = dwCursorPosition;
    bool didRemap = false;
    {
        LastErrorGuard errGuard;

        COORD anchor{};
        SHORT anchorBufW = 0;
        bool  hasAnchor = false;
        AcquireSRWLockShared(&g_psrlStateLock);
        if (g_psrlState.hOut == hConsoleOutput && g_psrlState.hasPromptAnchor) {
            anchor     = g_psrlState.promptAnchor;
            anchorBufW = g_psrlState.anchorBufWidth;
            hasAnchor  = true;
        }
        ReleaseSRWLockShared(&g_psrlStateLock);

        if (!hasAnchor) {
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        // Clear-screen (Ctrl+L) resets cursor to (0,0) -> clear anchor cleanly
        if (dwCursorPosition.X == 0 && dwCursorPosition.Y == 0 && (anchor.X > 0 || anchor.Y > 0)) {
            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                g_psrlState.hasPromptAnchor = false;
                g_psrlState.hasLastCursorAfterRender = false;
                g_psrlState.lastRemapActive = false;
            }
            ReleaseSRWLockExclusive(&g_psrlStateLock);
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        // Moves to or before promptAnchor (e.g. RenderErrorPrompt red '>' or redraw from start) pass untouched!
        if (dwCursorPosition.Y < anchor.Y ||
            (dwCursorPosition.Y == anchor.Y && dwCursorPosition.X <= anchor.X)) {
            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                g_psrlState.lastRemapActive = false;
            }
            ReleaseSRWLockExclusive(&g_psrlStateLock);
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        if (!g_origGetCsbi || !g_origGetCsbi(hConsoleOutput, &csbi) ||
            csbi.dwSize.X <= 0 || csbi.dwSize.Y <= 0) {
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }
        if (anchorBufW > 0 && csbi.dwSize.X != anchorBufW) {
            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                g_psrlState.hasPromptAnchor = false;
                g_psrlState.hasLastCursorAfterRender = false;
                g_psrlState.lastRemapActive = false;
            }
            ReleaseSRWLockExclusive(&g_psrlStateLock);
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        const SHORT bufW = csbi.dwSize.X;
        const SHORT bufH = csbi.dwSize.Y;
        const int rowSpan = static_cast<int>(dwCursorPosition.Y) - static_cast<int>(anchor.Y) + 1;
        if (rowSpan <= 0 || rowSpan > 32 || dwCursorPosition.Y >= bufH) {
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        if (dwCursorPosition.Y == anchor.Y) {
            // Fast single-row path (99.9% of interactive commands)
            const SHORT readW = static_cast<SHORT>(bufW - anchor.X);
            if (readW > 0 && readW <= 2048) {
                std::vector<CHAR_INFO> rawCells(static_cast<size_t>(readW));
                COORD bufSz{ readW, 1 };
                COORD bufOrigin{ 0, 0 };
                SMALL_RECT rc{ anchor.X, anchor.Y, static_cast<SHORT>(bufW - 1), anchor.Y };
                if (ReadConsoleOutputW(hConsoleOutput, rawCells.data(), bufSz, bufOrigin, &rc)) {
                    std::vector<ConsoleBufferCellInfo> cells(static_cast<size_t>(readW));
                    for (SHORT i = 0; i < readW; ++i) {
                        const auto& c = rawCells[static_cast<size_t>(i)];
                        cells[static_cast<size_t>(i)] = {
                            c.Char.UnicodeChar,
                            (c.Attributes & COMMON_LVB_LEADING_BYTE) != 0,
                            (c.Attributes & COMMON_LVB_TRAILING_BYTE) != 0
                        };
                    }
                    int rx = dwCursorPosition.X, ry = dwCursorPosition.Y;
                    if (RemapPsReadLine200CursorCoord(
                            anchor.X, anchor.Y, dwCursorPosition.X, dwCursorPosition.Y, bufW,
                            cells.data(), cells.size(), /*singleRow=*/true, rx, ry)) {
                        mappedPos.X = static_cast<SHORT>(rx);
                        mappedPos.Y = static_cast<SHORT>(ry);
                        didRemap = true;
                    }
                }
            }
        } else {
            // Multi-row path: read rows [anchor.Y .. dwCursorPosition.Y] to distinguish explicit
            // newline continuation (`Shift+Enter` -> `>> `) from soft-wrap across the right edge.
            const size_t totalCells = static_cast<size_t>(bufW) * static_cast<size_t>(rowSpan);
            if (totalCells > 0u && totalCells <= 16384u) {
                std::vector<CHAR_INFO> rawCells(totalCells);
                COORD bufSz{ bufW, static_cast<SHORT>(rowSpan) };
                COORD bufOrigin{ 0, 0 };
                SMALL_RECT rc{ 0, anchor.Y, static_cast<SHORT>(bufW - 1), dwCursorPosition.Y };
                if (ReadConsoleOutputW(hConsoleOutput, rawCells.data(), bufSz, bufOrigin, &rc)) {
                    std::vector<ConsoleBufferCellInfo> cells(totalCells);
                    for (size_t i = 0; i < totalCells; ++i) {
                        const auto& c = rawCells[i];
                        cells[i] = {
                            c.Char.UnicodeChar,
                            (c.Attributes & COMMON_LVB_LEADING_BYTE) != 0,
                            (c.Attributes & COMMON_LVB_TRAILING_BYTE) != 0
                        };
                    }
                    // Check if the row immediately preceding dwCursorPosition.Y ended early (explicit '\n')
                    const size_t prevRowEnd = static_cast<size_t>(rowSpan - 1) * static_cast<size_t>(bufW);
                    const bool prevRowWrapped =
                        (prevRowEnd >= 2u) &&
                        ((cells[prevRowEnd - 1u].ch != L' ' && cells[prevRowEnd - 1u].ch != L'\0') ||
                         (cells[prevRowEnd - 2u].ch != L' ' && cells[prevRowEnd - 2u].ch != L'\0'));

                    int rx = dwCursorPosition.X, ry = dwCursorPosition.Y;
                    if (!prevRowWrapped) {
                        // Explicit multi-line continuation (e.g. `>> a`) -> map strictly within reqY from col 0
                        const size_t curRowOff = static_cast<size_t>(rowSpan - 1) * static_cast<size_t>(bufW);
                        if (RemapPsReadLine200CursorCoord(
                                0, dwCursorPosition.Y, dwCursorPosition.X, dwCursorPosition.Y, bufW,
                                cells.data() + curRowOff, static_cast<size_t>(bufW), /*singleRow=*/true, rx, ry)) {
                            mappedPos.X = static_cast<SHORT>(rx);
                            mappedPos.Y = static_cast<SHORT>(ry);
                            didRemap = true;
                        }
                    } else {
                        if (RemapPsReadLine200CursorCoord(
                                anchor.X, anchor.Y, dwCursorPosition.X, dwCursorPosition.Y, bufW,
                                cells.data(), cells.size(), /*singleRow=*/false, rx, ry)) {
                            mappedPos.X = static_cast<SHORT>(rx);
                            mappedPos.Y = static_cast<SHORT>(ry);
                            didRemap = true;
                        }
                    }
                }
            }
        }

        AcquireSRWLockExclusive(&g_psrlStateLock);
        if (g_psrlState.hOut == hConsoleOutput) {
            g_psrlState.lastRemapActive = didRemap;
            g_psrlState.lastRemapReal   = mappedPos;
            g_psrlState.lastRemapBuggy  = dwCursorPosition;
        }
        ReleaseSRWLockExclusive(&g_psrlStateLock);
    }

    return g_origSetCursorPos(hConsoleOutput, mappedPos);
}

} // namespace

bool InstallPsReadLineConsoleHooks() {
    if (g_psrlHooksInstalled.load(std::memory_order_acquire)) {
        return true;
    }
    HMODULE hMod = GetModuleHandleW(L"kernelbase.dll");
    if (!hMod) hMod = GetModuleHandleW(L"kernel32.dll");
    if (!hMod) return false;

    auto hookFn = [&](const char* name, void* detour, void** origOut, void*& tgtOut) -> bool {
        void* fn = reinterpret_cast<void*>(GetProcAddress(hMod, name));
        if (!fn) return false;
        if (MH_CreateHook(fn, detour, origOut) == MH_OK) {
            MH_QueueEnableHook(fn);
            tgtOut = fn;
            return true;
        }
        return false;
    };

    const bool okInfo = hookFn("SetConsoleCursorInfo",       reinterpret_cast<void*>(&Hook_SetConsoleCursorInfo),       reinterpret_cast<void**>(&g_origSetCursorInfo), g_tgtSetCursorInfo);
    const bool okPos  = hookFn("SetConsoleCursorPosition",   reinterpret_cast<void*>(&Hook_SetConsoleCursorPosition),   reinterpret_cast<void**>(&g_origSetCursorPos),  g_tgtSetCursorPos);
    const bool okCsbi = hookFn("GetConsoleScreenBufferInfo", reinterpret_cast<void*>(&Hook_GetConsoleScreenBufferInfo), reinterpret_cast<void**>(&g_origGetCsbi),       g_tgtGetCsbi);
    hookFn("WriteConsoleW", reinterpret_cast<void*>(&Hook_WriteConsoleW), reinterpret_cast<void**>(&g_origWriteConsoleW), g_tgtWriteConsoleW);
    hookFn("WriteFile",     reinterpret_cast<void*>(&Hook_WriteFile),     reinterpret_cast<void**>(&g_origWriteFile),     g_tgtWriteFile);

    if (okInfo && okPos && okCsbi) {
        g_psrlHooksInstalled.store(true, std::memory_order_release);
        return true;
    }
    return false;
}

void UninstallPsReadLineConsoleHooks() {
    if (!g_psrlHooksInstalled.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    auto removeFn = [](void*& tgt) {
        if (tgt) {
            MH_DisableHook(tgt);
            MH_RemoveHook(tgt);
            tgt = nullptr;
        }
    };
    removeFn(g_tgtWriteFile);
    removeFn(g_tgtWriteConsoleW);
    removeFn(g_tgtGetCsbi);
    removeFn(g_tgtSetCursorPos);
    removeFn(g_tgtSetCursorInfo);
}

bool IsPsReadLineConsoleHookInstalled() noexcept {
    return g_psrlHooksInstalled.load(std::memory_order_acquire);
}

} // namespace saeot::hook
