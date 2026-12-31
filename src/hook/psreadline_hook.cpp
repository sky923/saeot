#include "psreadline_hook.h"
#include "hook_state.h"
#include "saeot_hook_api.h"
#include "../common/saeot_psreadline_compat.h"
#include "../common/saeot_wt_nfd.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <string>
#include <vector>

namespace saeot::hook {

namespace {

using FnSetConsoleCursorInfo         = BOOL(WINAPI*)(HANDLE, const CONSOLE_CURSOR_INFO*);
using FnSetConsoleCursorPosition     = BOOL(WINAPI*)(HANDLE, COORD);
using FnGetConsoleScreenBufferInfo   = BOOL(WINAPI*)(HANDLE, PCONSOLE_SCREEN_BUFFER_INFO);
using FnWriteConsoleW                = BOOL(WINAPI*)(HANDLE, const VOID*, DWORD, LPDWORD, LPVOID);
using FnWriteFile                    = BOOL(WINAPI*)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED);
using FnReadConsoleInputW            = BOOL(WINAPI*)(HANDLE, PINPUT_RECORD, DWORD, LPDWORD);
using FnPeekConsoleInputW            = BOOL(WINAPI*)(HANDLE, PINPUT_RECORD, DWORD, LPDWORD);
using FnGetNumberOfConsoleInputEvts  = BOOL(WINAPI*)(HANDLE, LPDWORD);
using FnK32GetMappedFileNameW        = DWORD(WINAPI*)(HANDLE, LPVOID, LPWSTR, DWORD);

static void* g_tgtSetCursorInfo    = nullptr;
static void* g_tgtSetCursorPos     = nullptr;
static void* g_tgtGetCsbi          = nullptr;
static void* g_tgtWriteConsoleW    = nullptr;
static void* g_tgtWriteFile        = nullptr;
static void* g_tgtReadConsoleInW   = nullptr;
static void* g_tgtPeekConsoleInW   = nullptr;
static void* g_tgtGetNumInputEvts  = nullptr;

static FnSetConsoleCursorInfo        g_origSetCursorInfo   = nullptr;
static FnSetConsoleCursorPosition    g_origSetCursorPos    = nullptr;
static FnGetConsoleScreenBufferInfo  g_origGetCsbi         = nullptr;
static FnWriteConsoleW               g_origWriteConsoleW   = nullptr;
static FnWriteFile                   g_origWriteFile       = nullptr;
static FnReadConsoleInputW           g_origReadConsoleInW  = nullptr;
static FnPeekConsoleInputW           g_origPeekConsoleInW  = nullptr;
static FnGetNumberOfConsoleInputEvts g_origGetNumInputEvts = nullptr;

static std::atomic<bool> g_psrlHooksInstalled{ false };
// -1 = unknown/not yet mapped, 0 = safe/upgraded PSReadLine (2.1+/2.4.5+), 1 = buggy PSReadLine 2.0.0 confirmed
static std::atomic<int>       g_buggyPsrl200State{ -1 };
static std::atomic<ULONGLONG> g_lastPsrlProbeTick{ 0 };
// -1 = unknown, 0 = classic conhost.exe ("ConsoleWindowClass"), 1 = ConPTY / WT ("PseudoConsoleWindow")
static std::atomic<int>       g_conptyHostState{ -1 };

// Windows Terminal ConPTY WriteFile NFD input hook state
static void*            g_tgtWtWriteFile   = nullptr;
static FnWriteFile      g_origWtWriteFile  = nullptr;
static std::atomic<bool> g_wtNfdHookInstalled{ false };

// Trivially-destructible synchronization & POD console state (zero static PE .tls / zero exit UAF)
static SRWLOCK g_psrlStateLock = SRWLOCK_INIT;
static constexpr size_t kPsrlRenderCap = 4096u;
static constexpr size_t kPsrlSynthCap  = 128u;

struct QueuedConsoleInput {
    INPUT_RECORD rec{};
    bool         isSynthetic = false;
};

struct PsrlConsoleState {
    HANDLE  hOut                     = nullptr;
    bool    inRenderPass             = false;
    bool    hasPromptAnchor          = false;
    COORD   promptAnchor             = { 0, 0 };
    SHORT   anchorBufWidth           = 0;
    bool    hasLastCursorAfterRender = false;
    COORD   lastCursorAfterRender    = { 0, 0 };
    bool    lastRemapActive          = false;
    COORD   lastRemapReal            = { 0, 0 };
    COORD   lastRemapBuggy           = { 0, 0 };

    // Per-pass capture (supports full redraws from promptAnchor AND incremental appends/splices)
    bool    wroteDuringPass          = false;
    bool    curPassRewroteFromAnchor = false;
    bool    curPassHasWriteStart     = false;
    COORD   curPassWriteStart        = { 0, 0 };
    bool    curPassInGhost           = false;
    bool    curPassSawGhost          = false;
    bool    curPassSawBackspace      = false;
    bool    curPassHasGrapheme       = false;
    size_t  curPassLen               = 0;
    wchar_t curPassBuf[kPsrlRenderCap]{};
    bool    curPassCursorExplicit     = false;
    size_t  curPassExplicitUtf16Idx   = 0;

    // Committed full prompt line buffer starting at promptAnchor (excludes ghost predictions & erase padding)
    bool    prevPassSawGhost         = false;
    bool    prevPassHasGrapheme      = false;
    size_t  prevPassLen              = 0;
    wchar_t prevPassBuf[kPsrlRenderCap]{};

    // Stale-tail cleanup for BMP Emoji_Presentation undercount (✨/✅/⭐/⚡) & transient mid-surrogate U+FFFD shrinkage
    bool    sawGraphemeOnPrompt      = false;
    bool    hasMaxRealEnd            = false;
    COORD   maxRealEnd               = { 0, 0 };

    // Shadow cursor index & tagged event queue for atomic multi-unit emoji Backspace/Delete/Left/Right
    bool               shadowEditSynced     = false;
    bool               shadowHasSelection   = false;
    size_t             shadowCursorUtf16Idx = 0;
    QueuedConsoleInput synthQueue[kPsrlSynthCap]{};
    size_t             synthHead            = 0;
    size_t             synthTail            = 0;
};
static PsrlConsoleState g_psrlState{};

static void ResetPromptStateLocked() noexcept {
    g_psrlState.hasPromptAnchor          = false;
    g_psrlState.hasLastCursorAfterRender = false;
    g_psrlState.lastRemapActive          = false;
    g_psrlState.curPassLen               = 0;
    g_psrlState.curPassHasGrapheme       = false;
    g_psrlState.curPassSawGhost          = false;
    g_psrlState.curPassSawBackspace       = false;
    g_psrlState.curPassCursorExplicit     = false;
    g_psrlState.prevPassLen               = 0;
    g_psrlState.prevPassHasGrapheme      = false;
    g_psrlState.prevPassSawGhost         = false;
    g_psrlState.sawGraphemeOnPrompt      = false;
    g_psrlState.hasMaxRealEnd            = false;
    g_psrlState.shadowEditSynced         = false;
    g_psrlState.shadowHasSelection       = false;
    g_psrlState.shadowCursorUtf16Idx     = 0;
    g_psrlState.synthHead                = 0;
    g_psrlState.synthTail                = 0;
}

static void ClearSynthQueueLocked() noexcept {
    g_psrlState.synthHead = 0;
    g_psrlState.synthTail = 0;
}

static bool PushSynthEventLocked(const INPUT_RECORD& rec, bool isSynthetic) noexcept {
    if (g_psrlState.synthHead == g_psrlState.synthTail) {
        g_psrlState.synthHead = 0;
        g_psrlState.synthTail = 0;
    } else if (g_psrlState.synthTail >= kPsrlSynthCap && g_psrlState.synthHead > 0u) {
        const size_t count = g_psrlState.synthTail - g_psrlState.synthHead;
        std::memmove(g_psrlState.synthQueue, g_psrlState.synthQueue + g_psrlState.synthHead,
                     count * sizeof(QueuedConsoleInput));
        g_psrlState.synthHead = 0;
        g_psrlState.synthTail = count;
    }
    if (g_psrlState.synthTail >= kPsrlSynthCap) return false;
    g_psrlState.synthQueue[g_psrlState.synthTail++] = QueuedConsoleInput{ rec, isSynthetic };
    return true;
}

// Prepends an array of tagged events right at the FRONT of synthQueue so expanding a queued real
// event inserts its synthetic continuations strictly BEFORE any subsequent queued real events!
static void PrependSynthEventsLocked(const QueuedConsoleInput* items, size_t count) noexcept {
    if (!items || count == 0u) return;
    const size_t existing = (g_psrlState.synthTail > g_psrlState.synthHead)
        ? (g_psrlState.synthTail - g_psrlState.synthHead) : 0u;
    if (count + existing > kPsrlSynthCap) {
        count = (kPsrlSynthCap > existing) ? (kPsrlSynthCap - existing) : 0u;
        if (count == 0u) return;
    }
    if (existing > 0u) {
        std::memmove(g_psrlState.synthQueue + count,
                     g_psrlState.synthQueue + g_psrlState.synthHead,
                     existing * sizeof(QueuedConsoleInput));
    }
    std::memcpy(g_psrlState.synthQueue, items, count * sizeof(QueuedConsoleInput));
    g_psrlState.synthHead = 0u;
    g_psrlState.synthTail = count + existing;
}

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
// Automatically returns false on fixed PSReadLine 2.1+/2.4.5+ (pwsh.exe).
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
        g_buggyPsrl200State.store(0, std::memory_order_release);
        return false;
    }
    return false;
}

static bool IsConPtyPseudoConsoleHost() noexcept {
    const int cached = g_conptyHostState.load(std::memory_order_acquire);
    if (cached >= 0) return cached == 1;

    HWND cw = GetConsoleWindow();
    if (!cw) return false;

    wchar_t cls[48]{};
    const int n = GetClassNameW(cw, cls, static_cast<int>(_countof(cls)));
    if (n <= 0) return false;

    const bool isPseudo = IsConPtyPseudoConsoleWindowClass(cls);
    g_conptyHostState.store(isPseudo ? 1 : 0, std::memory_order_release);
    return isPseudo;
}

static bool IsPsrlGraphemeCompatActive() noexcept {
    return GetHookState().IsPsReadLineCompatActive() && IsConPtyPseudoConsoleHost();
}

static bool IsPsrlNfdEnabled() noexcept {
    return GetHookState().GetNfdRenderMode() != kNfdRenderOff;
}

static void AppendRenderChunkLocked(const wchar_t* wbuf, size_t wlen) noexcept {
    if (!wbuf || wlen == 0u || g_psrlState.curPassLen >= kPsrlRenderCap) return;
    for (size_t i = 0u; i < wlen; ++i) {
        if (wbuf[i] == L'\x08') {
            g_psrlState.curPassSawBackspace = true;
            break;
        }
    }
    std::wstring tmp;
    AppendAnsiStrippedConsoleText(
        wbuf, wlen, tmp, kPsrlRenderCap - g_psrlState.curPassLen,
        g_psrlState.curPassInGhost, g_psrlState.curPassSawGhost);
    if (tmp.empty()) return;
    const size_t avail = kPsrlRenderCap - g_psrlState.curPassLen;
    const size_t copyN = std::min(tmp.size(), avail);
    if (copyN > 0u) {
        std::wmemcpy(g_psrlState.curPassBuf + g_psrlState.curPassLen, tmp.data(), copyN);
        g_psrlState.curPassLen += copyN;
        g_psrlState.wroteDuringPass = true;
        if (!g_psrlState.curPassHasGrapheme &&
            MightContainPsrlGraphemeSequence(g_psrlState.curPassBuf, g_psrlState.curPassLen)) {
            g_psrlState.curPassHasGrapheme = true;
        }
    }
}

// Builds the effective full prompt line starting at `promptAnchor` combining `prevPassBuf`
// and `curPassBuf` cleanly for BOTH full-line redraws AND incremental appends/splices.
static std::wstring BuildEffectivePromptLine(
    const wchar_t* prevBuf,
    size_t prevLen,
    const wchar_t* curBuf,
    size_t curLen,
    bool rewroteFromAnchor,
    bool hasWriteStart,
    COORD writeStart,
    COORD anchor,
    SHORT bufW,
    bool buggy200,
    bool enableNfd)
{
    if (rewroteFromAnchor || prevLen == 0u || !hasWriteStart || bufW <= 0) {
        return std::wstring(curBuf, curLen);
    }
    const size_t spliceIdx = MapRealCoordToPsrlUtf16Index(
        anchor.X, anchor.Y, writeStart.X, writeStart.Y, bufW,
        prevBuf, prevLen, buggy200, enableNfd);
    std::wstring combined;
    combined.reserve(std::min<size_t>(kPsrlRenderCap, spliceIdx + curLen));
    if (spliceIdx > 0u) {
        combined.append(prevBuf, std::min(spliceIdx, prevLen));
    }
    if (curLen > 0u && combined.size() < kPsrlRenderCap) {
        const size_t avail = kPsrlRenderCap - combined.size();
        combined.append(curBuf, std::min(curLen, avail));
    }
    return combined;
}

static bool IsAllSpaces(const wchar_t* s, size_t len) noexcept {
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] != L' ') return false;
    }
    return true;
}

static void TrimTrailingEraseSpaces(std::wstring& line, size_t keepMinLen) noexcept {
    while (line.size() > keepMinLen && line.back() == L' ') {
        line.pop_back();
    }
}

static int CoordLinearOffset(COORD c, SHORT bufW) noexcept {
    return static_cast<int>(c.Y) * static_cast<int>(bufW) + static_cast<int>(c.X);
}

static BOOL WINAPI Hook_SetConsoleCursorInfo(HANDLE hConsoleOutput, const CONSOLE_CURSOR_INFO* lpConsoleCursorInfo) {
    if (IsHookProcessTerminating() || !g_origSetCursorInfo) {
        return g_origSetCursorInfo ? g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo) : FALSE;
    }
    if (!lpConsoleCursorInfo || !GetHookState().IsPsReadLineCompatActive()) {
        return g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo);
    }
    const bool buggy200       = IsBuggyPsReadLine200Loaded();
    const bool graphemeActive = IsPsrlGraphemeCompatActive();
    if (!buggy200 && !graphemeActive) {
        return g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo);
    }

    if (!lpConsoleCursorInfo->bVisible) {
        const BOOL ok = g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo);
        if (!ok) return ok;
        LastErrorGuard errGuard;
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        const bool gotCsbi = (g_origGetCsbi && g_origGetCsbi(hConsoleOutput, &csbi));
        AcquireSRWLockExclusive(&g_psrlStateLock);
        if (g_psrlState.hOut != hConsoleOutput) {
            g_psrlState.hOut = hConsoleOutput;
            ResetPromptStateLocked();
        }
        g_psrlState.inRenderPass             = true;
        g_psrlState.wroteDuringPass          = false;
        g_psrlState.curPassRewroteFromAnchor = false;
        g_psrlState.curPassHasWriteStart     = false;
        g_psrlState.curPassInGhost           = false;
        g_psrlState.curPassSawGhost          = false;
        g_psrlState.curPassSawBackspace      = false;
        g_psrlState.curPassLen               = 0;
        g_psrlState.curPassHasGrapheme       = false;
        g_psrlState.curPassCursorExplicit     = false;
        g_psrlState.curPassExplicitUtf16Idx   = 0;
        if (gotCsbi) {
            if (g_psrlState.hasPromptAnchor &&
                (csbi.dwSize.X != g_psrlState.anchorBufWidth ||
                 csbi.dwCursorPosition.Y < g_psrlState.promptAnchor.Y ||
                 (g_psrlState.hasLastCursorAfterRender &&
                  csbi.dwCursorPosition.Y > g_psrlState.lastCursorAfterRender.Y &&
                  (!g_psrlState.hasMaxRealEnd || csbi.dwCursorPosition.Y > g_psrlState.maxRealEnd.Y)))) {
                ResetPromptStateLocked();
            }
            if (!g_psrlState.hasPromptAnchor) {
                g_psrlState.promptAnchor    = csbi.dwCursorPosition;
                g_psrlState.anchorBufWidth  = csbi.dwSize.X;
                g_psrlState.hasPromptAnchor = true;
            }
            g_psrlState.curPassHasWriteStart = true;
            g_psrlState.curPassWriteStart    = csbi.dwCursorPosition;
            g_psrlState.curPassRewroteFromAnchor =
                (csbi.dwCursorPosition.X == g_psrlState.promptAnchor.X &&
                 csbi.dwCursorPosition.Y == g_psrlState.promptAnchor.Y);
        }
        ReleaseSRWLockExclusive(&g_psrlStateLock);
        return ok;
    }

    // bVisible == TRUE: commit render pass & erase any stale BMP-emoji undercount tail BEFORE revealing cursor!
    {
        LastErrorGuard errGuard;
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        const bool gotCsbi = (g_origGetCsbi && g_origGetCsbi(hConsoleOutput, &csbi));
        const bool enableNfd = IsPsrlNfdEnabled();

        // Snapshot state under shared lock, compute outside lock, commit under exclusive lock
        bool  isTracked   = false;
        bool  wrote       = false;
        bool  rewroteAnch = false;
        bool  hasWStart   = false;
        COORD wStart      = { 0, 0 };
        COORD anchor      = { 0, 0 };
        SHORT anchorBufW  = 0;
        bool  sawGhost    = false;
        bool  sawBs       = false;
        bool  curExplicit = false;
        size_t curExpIdx  = 0;
        bool  sawGrapheme = false;
        bool  hasMaxEnd   = false;
        COORD maxEnd      = { 0, 0 };
        std::wstring prevCopy;
        std::wstring curCopy;

        AcquireSRWLockShared(&g_psrlStateLock);
        if (g_psrlState.hOut == hConsoleOutput) {
            isTracked   = true;
            wrote       = g_psrlState.wroteDuringPass;
            rewroteAnch = g_psrlState.curPassRewroteFromAnchor;
            hasWStart   = g_psrlState.curPassHasWriteStart;
            wStart      = g_psrlState.curPassWriteStart;
            anchor      = g_psrlState.promptAnchor;
            anchorBufW  = g_psrlState.anchorBufWidth;
            sawGhost    = g_psrlState.curPassSawGhost;
            sawBs       = g_psrlState.curPassSawBackspace;
            curExplicit = g_psrlState.curPassCursorExplicit;
            curExpIdx   = g_psrlState.curPassExplicitUtf16Idx;
            sawGrapheme = g_psrlState.sawGraphemeOnPrompt || g_psrlState.curPassHasGrapheme;
            hasMaxEnd   = g_psrlState.hasMaxRealEnd;
            maxEnd      = g_psrlState.maxRealEnd;
            if (g_psrlState.prevPassLen > 0u) {
                prevCopy.assign(g_psrlState.prevPassBuf, g_psrlState.prevPassLen);
            }
            if (g_psrlState.curPassLen > 0u) {
                curCopy.assign(g_psrlState.curPassBuf, g_psrlState.curPassLen);
            }
        }
        ReleaseSRWLockShared(&g_psrlStateLock);

        if (isTracked && graphemeActive && gotCsbi && anchorBufW > 0 && csbi.dwSize.X == anchorBufW) {
            std::wstring committed = prevCopy;
            if (wrote) {
                const bool atAnchorNow =
                    (csbi.dwCursorPosition.X == anchor.X && csbi.dwCursorPosition.Y == anchor.Y);
                if (atAnchorNow && (IsAllSpaces(curCopy.data(), curCopy.size()) || sawBs) && !sawGhost) {
                    // Line was erased completely (Esc / Backspace on last char via "\b \b" / spaces)
                    committed.clear();
                } else {
                    committed = BuildEffectivePromptLine(
                        prevCopy.data(), prevCopy.size(),
                        curCopy.data(), curCopy.size(),
                        rewroteAnch, hasWStart, wStart, anchor, anchorBufW, buggy200, enableNfd);
                    if (curExplicit) {
                        // Trim trailing erase-padding spaces written by PSReadLine past the final cursor
                        TrimTrailingEraseSpaces(committed, std::min(curExpIdx, committed.size()));
                    } else if (sawBs && !committed.empty() && committed.back() == L' ') {
                        // "\b \b" erased trailing character: sync length to live real cursor
                        const size_t realIdx = MapRealCoordToPsrlUtf16Index(
                            anchor.X, anchor.Y, csbi.dwCursorPosition.X, csbi.dwCursorPosition.Y,
                            anchorBufW, committed.data(), committed.size(), buggy200, enableNfd);
                        if (realIdx < committed.size() &&
                            IsAllSpaces(committed.data() + realIdx, committed.size() - realIdx)) {
                            committed.resize(realIdx);
                        }
                    }
                }
            }

            int psEndX = anchor.X, psEndY = anchor.Y;
            int realEndX = anchor.X, realEndY = anchor.Y;
            bool curHasUnder = false;
            if (!committed.empty()) {
                ComputePsReadLineGraphemeEndCoords(
                    anchor.X, anchor.Y, anchorBufW,
                    committed.data(), committed.size(), buggy200, enableNfd,
                    psEndX, psEndY, realEndX, realEndY, &curHasUnder);
            }
            const COORD curRealEnd{ static_cast<SHORT>(realEndX), static_cast<SHORT>(realEndY) };

            // Clean up any stale cells left behind when:
            // (a) PSReadLine undercounted BMP Emoji_Presentation glyphs (e.g. 8x ✨ -> Esc only wrote 8 spaces), OR
            // (b) A streaming surrogate/ZWJ cluster temporarily produced a trailing U+FFFD cell that shrank when completed!
            const bool committedHasGrapheme =
                !committed.empty() && MightContainPsrlGraphemeSequence(committed.data(), committed.size());
            if (wrote && (sawGrapheme || curHasUnder || committedHasGrapheme) && !sawGhost && hasMaxEnd &&
                csbi.dwSize.Y > 0 && curRealEnd.Y < csbi.dwSize.Y) {
                const int curOff = CoordLinearOffset(curRealEnd, anchorBufW);
                const int maxOff = CoordLinearOffset(maxEnd, anchorBufW);
                if (maxOff > curOff) {
                    const int maxTotal = static_cast<int>(csbi.dwSize.X) * static_cast<int>(csbi.dwSize.Y);
                    const int clampedMax = std::min(maxOff, maxTotal);
                    const int gap = clampedMax - curOff;
                    if (gap > 0 && gap <= 4096) {
                        DWORD written = 0;
                        FillConsoleOutputCharacterW(hConsoleOutput, L' ', static_cast<DWORD>(gap), curRealEnd, &written);
                        FillConsoleOutputAttribute(hConsoleOutput, csbi.wAttributes, static_cast<DWORD>(gap), curRealEnd, &written);
                    }
                }
            }

            const size_t newCursorIdx = curExplicit
                ? std::min(curExpIdx, committed.size())
                : MapRealCoordToPsrlUtf16Index(
                    anchor.X, anchor.Y, csbi.dwCursorPosition.X, csbi.dwCursorPosition.Y,
                    anchorBufW, committed.data(), committed.size(), buggy200, enableNfd);

            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                g_psrlState.inRenderPass = false;
                if (wrote) {
                    const size_t copyN = std::min(committed.size(), kPsrlRenderCap);
                    g_psrlState.prevPassLen         = copyN;
                    g_psrlState.prevPassSawGhost    = sawGhost;
                    g_psrlState.prevPassHasGrapheme =
                        copyN > 0u && MightContainPsrlGraphemeSequence(committed.data(), copyN);
                    if (copyN > 0u) {
                        std::wmemcpy(g_psrlState.prevPassBuf, committed.data(), copyN);
                    }
                    if (curHasUnder || g_psrlState.prevPassHasGrapheme) {
                        g_psrlState.sawGraphemeOnPrompt = true;
                    }
                    if (!sawGhost || !g_psrlState.hasMaxRealEnd ||
                        CoordLinearOffset(curRealEnd, anchorBufW) >
                        CoordLinearOffset(g_psrlState.maxRealEnd, anchorBufW)) {
                        g_psrlState.maxRealEnd    = curRealEnd;
                        g_psrlState.hasMaxRealEnd = true;
                    }
                }
                g_psrlState.lastCursorAfterRender    = csbi.dwCursorPosition;
                g_psrlState.hasLastCursorAfterRender = true;
                // Only resync shadow cursor when synthQueue has no in-flight atomic continuations!
                if (g_psrlState.synthHead == g_psrlState.synthTail) {
                    g_psrlState.shadowCursorUtf16Idx = newCursorIdx;
                    g_psrlState.shadowEditSynced     = true;
                }
            }
            ReleaseSRWLockExclusive(&g_psrlStateLock);
        } else if (isTracked) {
            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                g_psrlState.inRenderPass = false;
                if (wrote) {
                    g_psrlState.prevPassLen         = g_psrlState.curPassLen;
                    g_psrlState.prevPassHasGrapheme = g_psrlState.curPassHasGrapheme;
                    g_psrlState.prevPassSawGhost    = g_psrlState.curPassSawGhost;
                    if (g_psrlState.curPassLen > 0u) {
                        std::wmemcpy(g_psrlState.prevPassBuf, g_psrlState.curPassBuf, g_psrlState.curPassLen);
                    }
                }
                if (gotCsbi) {
                    g_psrlState.lastCursorAfterRender    = csbi.dwCursorPosition;
                    g_psrlState.hasLastCursorAfterRender = true;
                }
            }
            ReleaseSRWLockExclusive(&g_psrlStateLock);
        }
    }

    return g_origSetCursorInfo(hConsoleOutput, lpConsoleCursorInfo);
}

static void OnConsoleWriteActivity(HANDLE hOut, const wchar_t* wbuf, DWORD wlen, bool hasNewline) noexcept {
    AcquireSRWLockExclusive(&g_psrlStateLock);
    if (g_psrlState.hOut == hOut) {
        g_psrlState.lastRemapActive = false;
        if (g_psrlState.inRenderPass) {
            if (wbuf && wlen > 0u) {
                AppendRenderChunkLocked(wbuf, static_cast<size_t>(wlen));
            }
        } else if (hasNewline) {
            ResetPromptStateLocked();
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
    if (ok && lpBuffer && nNumberOfCharsToWrite > 0 &&
        (g_buggyPsrl200State.load(std::memory_order_relaxed) == 1 || IsPsrlGraphemeCompatActive())) {
        LastErrorGuard errGuard;
        bool hasNl = false;
        const wchar_t* wbuf = static_cast<const wchar_t*>(lpBuffer);
        const DWORD scanLim = std::min<DWORD>(nNumberOfCharsToWrite, 4096u);
        for (DWORD i = 0; i < scanLim; ++i) {
            if (wbuf[i] == L'\n') { hasNl = true; break; }
        }
        OnConsoleWriteActivity(hConsoleOutput, wbuf, scanLim, hasNl);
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
        (g_buggyPsrl200State.load(std::memory_order_relaxed) == 1 || IsPsrlGraphemeCompatActive())) {
        LastErrorGuard errGuard;
        bool isTrackedHandle = false;
        bool inPass = false;
        AcquireSRWLockShared(&g_psrlStateLock);
        isTrackedHandle = (g_psrlState.hOut == hFile);
        inPass = g_psrlState.inRenderPass;
        ReleaseSRWLockShared(&g_psrlStateLock);
        if (isTrackedHandle) {
            const uint8_t* bytes = static_cast<const uint8_t*>(lpBuffer);
            const DWORD scanLim = std::min<DWORD>(nNumberOfBytesToWrite, 8192u);
            const bool hasNl = (std::memchr(bytes, '\n', scanLim) != nullptr);
            if (inPass) {
                const int wLen = MultiByteToWideChar(
                    CP_UTF8, 0, reinterpret_cast<LPCCH>(bytes), static_cast<int>(scanLim), nullptr, 0);
                if (wLen > 0 && wLen <= 4096) {
                    std::wstring wide(static_cast<size_t>(wLen), L'\0');
                    MultiByteToWideChar(
                        CP_UTF8, 0, reinterpret_cast<LPCCH>(bytes), static_cast<int>(scanLim), wide.data(), wLen);
                    OnConsoleWriteActivity(hFile, wide.data(), static_cast<DWORD>(wide.size()), hasNl);
                } else {
                    OnConsoleWriteActivity(hFile, nullptr, 0, hasNl);
                }
            } else {
                OnConsoleWriteActivity(hFile, nullptr, 0, hasNl);
            }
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
    if (!ok || !lpConsoleScreenBufferInfo || !GetHookState().IsPsReadLineCompatActive()) {
        return ok;
    }
    // Preserve PSReadLine RecomputeInitialCoords() CursorTop consistency across soft-wrapped rows
    // where PSReadLine's width wrapped onto a different row than OpenConsole's grapheme width
    // (covers BOTH compound-emoji/NFD overcount wraps AND BMP-emoji undercount wraps!).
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
    const bool buggy200       = (g_buggyPsrl200State.load(std::memory_order_acquire) == 1);
    const bool graphemeActive = IsPsrlGraphemeCompatActive();
    if (!GetHookState().IsPsReadLineCompatActive() || (!buggy200 && !graphemeActive)) {
        return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
    }

    COORD mappedPos = dwCursorPosition;
    bool  didRemap  = false;
    bool  haveMappedUtf16Idx = false;
    size_t mappedUtf16Idx    = 0u;
    {
        LastErrorGuard errGuard;

        COORD anchor{};
        SHORT anchorBufW = 0;
        bool  hasAnchor  = false;
        bool  inPass     = false;
        bool  wrote      = false;
        bool  rewroteAnch = false;
        bool  hasWStart  = false;
        COORD wStart     = { 0, 0 };
        bool  hasGraphemeCandidate = false;
        std::wstring prevCopy;
        std::wstring curCopy;

        AcquireSRWLockShared(&g_psrlStateLock);
        if (g_psrlState.hOut == hConsoleOutput && g_psrlState.hasPromptAnchor) {
            anchor              = g_psrlState.promptAnchor;
            anchorBufW          = g_psrlState.anchorBufWidth;
            hasAnchor           = true;
            inPass              = g_psrlState.inRenderPass;
            wrote               = g_psrlState.wroteDuringPass;
            rewroteAnch         = g_psrlState.curPassRewroteFromAnchor;
            hasWStart           = g_psrlState.curPassHasWriteStart;
            wStart              = g_psrlState.curPassWriteStart;
            if (graphemeActive) {
                if (wrote) {
                    if (g_psrlState.curPassLen > 0u) {
                        curCopy.assign(g_psrlState.curPassBuf, g_psrlState.curPassLen);
                    }
                    if (!rewroteAnch && g_psrlState.prevPassLen > 0u) {
                        prevCopy.assign(g_psrlState.prevPassBuf, g_psrlState.prevPassLen);
                    }
                    hasGraphemeCandidate = g_psrlState.curPassHasGrapheme ||
                                           (!rewroteAnch && g_psrlState.prevPassHasGrapheme) ||
                                           buggy200;
                } else if (g_psrlState.prevPassLen > 0u) {
                    prevCopy.assign(g_psrlState.prevPassBuf, g_psrlState.prevPassLen);
                    hasGraphemeCandidate = g_psrlState.prevPassHasGrapheme || buggy200;
                }
            }
        }
        ReleaseSRWLockShared(&g_psrlStateLock);

        if (!hasAnchor) {
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        // Clear-screen (Ctrl+L) resets cursor to (0,0) -> clear anchor cleanly
        if (dwCursorPosition.X == 0 && dwCursorPosition.Y == 0 && (anchor.X > 0 || anchor.Y > 0)) {
            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                ResetPromptStateLocked();
            }
            ReleaseSRWLockExclusive(&g_psrlStateLock);
            return g_origSetCursorPos(hConsoleOutput, dwCursorPosition);
        }

        // Moves to or before promptAnchor (redraw start, Home, or final park after clearing line)
        if (dwCursorPosition.Y < anchor.Y ||
            (dwCursorPosition.Y == anchor.Y && dwCursorPosition.X <= anchor.X)) {
            AcquireSRWLockExclusive(&g_psrlStateLock);
            if (g_psrlState.hOut == hConsoleOutput) {
                g_psrlState.lastRemapActive = false;
                if (dwCursorPosition.X == anchor.X && dwCursorPosition.Y == anchor.Y) {
                    if (inPass) {
                        if (!g_psrlState.wroteDuringPass) {
                            // Fresh PSReadLine rewrite starting at promptAnchor
                            g_psrlState.curPassRewroteFromAnchor = true;
                            g_psrlState.curPassHasWriteStart     = true;
                            g_psrlState.curPassWriteStart        = anchor;
                            g_psrlState.curPassInGhost           = false;
                            g_psrlState.curPassSawGhost          = false;
                            g_psrlState.curPassSawBackspace      = false;
                            g_psrlState.curPassLen               = 0;
                            g_psrlState.curPassHasGrapheme       = false;
                            g_psrlState.curPassCursorExplicit    = false;
                        } else {
                            // End-of-pass cursor park back at promptAnchor (e.g. Esc / Home during render)
                            g_psrlState.curPassCursorExplicit    = true;
                            g_psrlState.curPassExplicitUtf16Idx  = 0;
                        }
                    } else {
                        // Pure Home movement outside render pass
                        g_psrlState.shadowCursorUtf16Idx = 0;
                        g_psrlState.shadowEditSynced     = true;
                    }
                }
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
                ResetPromptStateLocked();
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

        // Priority 1 (Windows Terminal / ConPTY only): Unified Emoji + NFD grapheme cursor parity
        // Covers BOTH overcount (ZWJ/skin-tone/flag/keycap/NFD/PS 5.1 ❤️) AND undercount (BMP ✨/✅/⭐/⚡)!
        if (graphemeActive && hasGraphemeCandidate) {
            const bool enableNfd = IsPsrlNfdEnabled();
            std::wstring renderedLine = wrote
                ? BuildEffectivePromptLine(
                    prevCopy.data(), prevCopy.size(),
                    curCopy.data(), curCopy.size(),
                    rewroteAnch, hasWStart, wStart, anchor, bufW, buggy200, enableNfd)
                : prevCopy;

            if (!renderedLine.empty()) {
                int rx = dwCursorPosition.X, ry = dwCursorPosition.Y;
                size_t uIdx = 0u;
                const bool changed = RemapPsReadLineGraphemeCursorCoord(
                    anchor.X, anchor.Y, dwCursorPosition.X, dwCursorPosition.Y, bufW,
                    renderedLine.data(), renderedLine.size(), buggy200, enableNfd,
                    rx, ry, &uIdx);
                mappedUtf16Idx     = uIdx;
                haveMappedUtf16Idx = true;
                if (changed && ry >= 0 && ry < bufH) {
                    mappedPos.X = static_cast<SHORT>(rx);
                    mappedPos.Y = static_cast<SHORT>(ry);
                    didRemap = true;
                }
            }
        }

        // Priority 2: Windows 11 PSReadLine 2.0.0 narrow-symbol (U+2189..U+FFE6, e.g. ) 2-cell width bug
        // (Used in classic conhost.exe and as fallback in ConPTY when no rendered capture was present)
        if (!didRemap && buggy200) {
            if (dwCursorPosition.Y == anchor.Y) {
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
                        const size_t prevRowStart = static_cast<size_t>(rowSpan - 2) * static_cast<size_t>(bufW);
                        const size_t prevRowEnd   = prevRowStart + static_cast<size_t>(bufW);
                        size_t lastValid = prevRowEnd;
                        while (lastValid > prevRowStart && cells[lastValid - 1u].ch == L'\0') {
                            --lastValid;
                        }
                        const bool prevRowWrapped =
                            (lastValid >= prevRowStart + 2u) &&
                            (cells[lastValid - 1u].ch != L' ' || cells[lastValid - 2u].ch != L' ');

                        int rx = dwCursorPosition.X, ry = dwCursorPosition.Y;
                        if (!prevRowWrapped) {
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
        }

        AcquireSRWLockExclusive(&g_psrlStateLock);
        if (g_psrlState.hOut == hConsoleOutput) {
            g_psrlState.lastRemapActive = didRemap;
            g_psrlState.lastRemapReal   = mappedPos;
            g_psrlState.lastRemapBuggy  = dwCursorPosition;
            if (haveMappedUtf16Idx) {
                if (g_psrlState.inRenderPass) {
                    if (g_psrlState.wroteDuringPass) {
                        g_psrlState.curPassCursorExplicit   = true;
                        g_psrlState.curPassExplicitUtf16Idx = mappedUtf16Idx;
                    } else {
                        // Start of partial suffix rewrite inside the line
                        g_psrlState.curPassHasWriteStart = true;
                        g_psrlState.curPassWriteStart    = mappedPos;
                    }
                } else {
                    g_psrlState.shadowCursorUtf16Idx = mappedUtf16Idx;
                    g_psrlState.shadowEditSynced     = true;
                }
            }
        }
        ReleaseSRWLockExclusive(&g_psrlStateLock);
    }

    return g_origSetCursorPos(hConsoleOutput, mappedPos);
}

// ============================================================================
// Atomic Multi-Unit Emoji Backspace / Delete / Left / Right Input Hooks
// Active strictly inside Windows Terminal / ConPTY (`PseudoConsoleWindow`) when
// PSReadLine is reading raw key events (`ENABLE_LINE_INPUT == 0`).
// Expands a single Backspace/Delete/Left/Right keystroke across the entire
// emoji grapheme cluster (😀/🔥/❤️/👍🏽/🇰🇷/👨‍👩‍👧‍👦/1️⃣/🏴󠁧󠁢󠁥󠁮󠁧󠁿) so PSReadLine consumes
// the full cluster in one atomic render pass with ZERO U+FFFD lone surrogates!
// ============================================================================

static bool IsPsrlAtomicExpandableKeyDown(const INPUT_RECORD& ir, WORD& outVk) noexcept {
    if (ir.EventType != KEY_EVENT) return false;
    const auto& ke = ir.Event.KeyEvent;
    if (!ke.bKeyDown) return false;
    const WORD vk = ke.wVirtualKeyCode;
    if (vk != VK_BACK && vk != VK_DELETE && vk != VK_LEFT && vk != VK_RIGHT) return false;
    constexpr DWORD kDisallowMods =
        LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED | LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED;
    if ((ke.dwControlKeyState & kDisallowMods) != 0u) return false;
    // Allow Shift only for Shift+Left / Shift+Right selection (never Shift+Back/Delete)
    if ((ke.dwControlKeyState & SHIFT_PRESSED) != 0u && (vk == VK_BACK || vk == VK_DELETE)) return false;
    outVk = vk;
    return true;
}

static BOOL WINAPI Hook_PeekConsoleInputW(
    HANDLE hConsoleInput,
    PINPUT_RECORD lpBuffer,
    DWORD nLength,
    LPDWORD lpNumberOfEventsRead)
{
    if (IsHookProcessTerminating() || !g_origPeekConsoleInW) {
        return g_origPeekConsoleInW
            ? g_origPeekConsoleInW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead)
            : FALSE;
    }
    if (lpBuffer && nLength > 0u && lpNumberOfEventsRead && IsPsrlGraphemeCompatActive()) {
        AcquireSRWLockShared(&g_psrlStateLock);
        const size_t avail = (g_psrlState.synthTail > g_psrlState.synthHead)
            ? (g_psrlState.synthTail - g_psrlState.synthHead) : 0u;
        if (avail > 0u) {
            const DWORD take = static_cast<DWORD>(std::min<size_t>(avail, nLength));
            for (DWORD i = 0; i < take; ++i) {
                lpBuffer[i] = g_psrlState.synthQueue[g_psrlState.synthHead + i].rec;
            }
            *lpNumberOfEventsRead = take;
            ReleaseSRWLockShared(&g_psrlStateLock);
            return TRUE;
        }
        ReleaseSRWLockShared(&g_psrlStateLock);
    }
    return g_origPeekConsoleInW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
}

static BOOL WINAPI Hook_GetNumberOfConsoleInputEvents(
    HANDLE hConsoleInput,
    LPDWORD lpcNumberOfEvents)
{
    if (IsHookProcessTerminating() || !g_origGetNumInputEvts) {
        return g_origGetNumInputEvts
            ? g_origGetNumInputEvts(hConsoleInput, lpcNumberOfEvents)
            : FALSE;
    }
    const BOOL ok = g_origGetNumInputEvts(hConsoleInput, lpcNumberOfEvents);
    if (ok && lpcNumberOfEvents && IsPsrlGraphemeCompatActive()) {
        AcquireSRWLockShared(&g_psrlStateLock);
        const size_t avail = (g_psrlState.synthTail > g_psrlState.synthHead)
            ? (g_psrlState.synthTail - g_psrlState.synthHead) : 0u;
        ReleaseSRWLockShared(&g_psrlStateLock);
        if (avail > 0u) {
            *lpcNumberOfEvents += static_cast<DWORD>(avail);
        }
    }
    return ok;
}

// Processes a single REAL INPUT_RECORD against our shadow prompt buffer under exclusive lock.
// If it expands into multiple atomic emoji steps, mutates `ev` to wRepeatCount=1 and appends
// synthetic continuations + any coalesced remaining repeats into `outPrepends`.
static void ProcessRealConsoleInputLocked(
    INPUT_RECORD& ev,
    bool buggy200,
    bool enableNfd,
    std::vector<QueuedConsoleInput>& outPrepends)
{
    if (ev.EventType != KEY_EVENT || !ev.Event.KeyEvent.bKeyDown) return;

    if (!g_psrlState.hasPromptAnchor || g_psrlState.inRenderPass ||
        !g_psrlState.shadowEditSynced || g_psrlState.prevPassLen == 0u ||
        !g_psrlState.prevPassHasGrapheme)
    {
        const WORD vk = ev.Event.KeyEvent.wVirtualKeyCode;
        if (vk == VK_RETURN || vk == VK_ESCAPE) {
            g_psrlState.shadowHasSelection = false;
            ClearSynthQueueLocked();
        }
        return;
    }

    WORD vk = 0;
    if (!IsPsrlAtomicExpandableKeyDown(ev, vk)) {
        const WORD rawVk = ev.Event.KeyEvent.wVirtualKeyCode;
        const DWORD mods = ev.Event.KeyEvent.dwControlKeyState;
        const bool isModifierOnly =
            (rawVk == VK_SHIFT || rawVk == VK_CONTROL || rawVk == VK_MENU ||
             rawVk == VK_LWIN  || rawVk == VK_RWIN    || rawVk == VK_CAPITAL);
        if (!isModifierOnly) {
            const bool hasCtrl  = (mods & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0u;
            const bool hasShift = (mods & SHIFT_PRESSED) != 0u;
            if ((hasCtrl && rawVk == 'A') || (hasShift && (rawVk == VK_HOME || rawVk == VK_END))) {
                g_psrlState.shadowHasSelection = true;
            } else {
                g_psrlState.shadowHasSelection = false;
            }
            g_psrlState.shadowEditSynced = false;
            if (rawVk == VK_RETURN || rawVk == VK_ESCAPE) {
                ClearSynthQueueLocked();
            }
        }
        return;
    }

    const bool backward = (vk == VK_BACK || vk == VK_LEFT);
    const bool isDelete = (vk == VK_BACK || vk == VK_DELETE);
    const bool isShiftSelect =
        !isDelete && ((ev.Event.KeyEvent.dwControlKeyState & SHIFT_PRESSED) != 0u);
    if (isDelete && g_psrlState.shadowHasSelection) {
        // Active text selection exists: let PSReadLine's single Backspace/Delete remove the
        // selected range without expanding into adjacent unselected emoji clusters!
        g_psrlState.shadowHasSelection = false;
        g_psrlState.shadowEditSynced   = false;
        return;
    }
    g_psrlState.shadowHasSelection = isShiftSelect;
    const WORD origRep  = std::max<WORD>(1u, ev.Event.KeyEvent.wRepeatCount);

    size_t clStart = g_psrlState.shadowCursorUtf16Idx;
    size_t clEnd   = g_psrlState.shadowCursorUtf16Idx;
    const size_t steps = ComputePsrlAtomicEmojiEditSteps(
        g_psrlState.prevPassBuf, g_psrlState.prevPassLen,
        g_psrlState.shadowCursorUtf16Idx, buggy200, enableNfd, backward,
        clStart, clEnd);

    if (steps >= 2u) {
        if (isDelete) {
            if (clEnd > clStart && clEnd <= g_psrlState.prevPassLen) {
                const size_t tailLen = g_psrlState.prevPassLen - clEnd;
                if (tailLen > 0u) {
                    std::wmemmove(g_psrlState.prevPassBuf + clStart,
                                  g_psrlState.prevPassBuf + clEnd, tailLen);
                }
                g_psrlState.prevPassLen -= (clEnd - clStart);
                g_psrlState.shadowCursorUtf16Idx = clStart;
            }
        } else {
            g_psrlState.shadowCursorUtf16Idx = backward ? clStart : clEnd;
        }

        INPUT_RECORD singleEv = ev;
        singleEv.Event.KeyEvent.wRepeatCount = 1u;
        ev = singleEv;

        const size_t extraSteps = std::min<size_t>(steps - 1u, 32u);
        for (size_t s = 0u; s < extraSteps; ++s) {
            outPrepends.push_back(QueuedConsoleInput{ singleEv, /*isSynthetic=*/true });
        }
        for (WORD r = 1u; r < origRep; ++r) {
            outPrepends.push_back(QueuedConsoleInput{ singleEv, /*isSynthetic=*/false });
        }
    } else {
        const size_t stepUnits = (buggy200 && clEnd > clStart &&
            ((backward && clStart + 2u == g_psrlState.shadowCursorUtf16Idx) ||
             (!backward && clStart + 2u == clEnd)))
            ? 2u : 1u;
        if (isDelete) {
            if (backward && g_psrlState.shadowCursorUtf16Idx >= stepUnits) {
                const size_t delStart = g_psrlState.shadowCursorUtf16Idx - stepUnits;
                const size_t tailLen  = g_psrlState.prevPassLen - g_psrlState.shadowCursorUtf16Idx;
                if (tailLen > 0u) {
                    std::wmemmove(g_psrlState.prevPassBuf + delStart,
                                  g_psrlState.prevPassBuf + g_psrlState.shadowCursorUtf16Idx, tailLen);
                }
                g_psrlState.prevPassLen -= stepUnits;
                g_psrlState.shadowCursorUtf16Idx = delStart;
            } else if (!backward && g_psrlState.shadowCursorUtf16Idx + stepUnits <= g_psrlState.prevPassLen) {
                const size_t delEnd  = g_psrlState.shadowCursorUtf16Idx + stepUnits;
                const size_t tailLen = g_psrlState.prevPassLen - delEnd;
                if (tailLen > 0u) {
                    std::wmemmove(g_psrlState.prevPassBuf + g_psrlState.shadowCursorUtf16Idx,
                                  g_psrlState.prevPassBuf + delEnd, tailLen);
                }
                g_psrlState.prevPassLen -= stepUnits;
            }
        } else {
            if (backward && g_psrlState.shadowCursorUtf16Idx >= stepUnits) {
                g_psrlState.shadowCursorUtf16Idx -= stepUnits;
            } else if (!backward && g_psrlState.shadowCursorUtf16Idx + stepUnits <= g_psrlState.prevPassLen) {
                g_psrlState.shadowCursorUtf16Idx += stepUnits;
            }
        }
        if (origRep > 1u) {
            INPUT_RECORD singleEv = ev;
            singleEv.Event.KeyEvent.wRepeatCount = 1u;
            ev = singleEv;
            for (WORD r = 1u; r < origRep; ++r) {
                outPrepends.push_back(QueuedConsoleInput{ singleEv, /*isSynthetic=*/false });
            }
        }
    }
}

static BOOL WINAPI Hook_ReadConsoleInputW(
    HANDLE hConsoleInput,
    PINPUT_RECORD lpBuffer,
    DWORD nLength,
    LPDWORD lpNumberOfEventsRead)
{
    if (IsHookProcessTerminating() || !g_origReadConsoleInW) {
        return g_origReadConsoleInW
            ? g_origReadConsoleInW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead)
            : FALSE;
    }
    if (!lpBuffer || nLength == 0u || !lpNumberOfEventsRead || !IsPsrlGraphemeCompatActive()) {
        return g_origReadConsoleInW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
    }

    const bool buggy200  = (g_buggyPsrl200State.load(std::memory_order_acquire) == 1);
    const bool enableNfd = IsPsrlNfdEnabled();

    // 1. Drain queued events first: synthetic continuations pass directly; queued REAL events
    //    (e.g. from a multi-event burst or coalesced wRepeatCount > 1) still expand atomically!
    {
        AcquireSRWLockExclusive(&g_psrlStateLock);
        const size_t avail = (g_psrlState.synthTail > g_psrlState.synthHead)
            ? (g_psrlState.synthTail - g_psrlState.synthHead) : 0u;
        if (avail > 0u) {
            DWORD outCount = 0u;
            while (outCount < nLength && g_psrlState.synthHead < g_psrlState.synthTail) {
                QueuedConsoleInput qi = g_psrlState.synthQueue[g_psrlState.synthHead++];
                if (g_psrlState.synthHead == g_psrlState.synthTail) {
                    g_psrlState.synthHead = 0u;
                    g_psrlState.synthTail = 0u;
                }
                if (qi.isSynthetic) {
                    lpBuffer[outCount++] = qi.rec;
                    continue;
                }
                std::vector<QueuedConsoleInput> prepends;
                ProcessRealConsoleInputLocked(qi.rec, buggy200, enableNfd, prepends);
                lpBuffer[outCount++] = qi.rec;
                if (!prepends.empty()) {
                    PrependSynthEventsLocked(prepends.data(), prepends.size());
                    break;
                }
            }
            *lpNumberOfEventsRead = outCount;
            ReleaseSRWLockExclusive(&g_psrlStateLock);
            return TRUE;
        }
        ReleaseSRWLockExclusive(&g_psrlStateLock);
    }

    const BOOL ok = g_origReadConsoleInW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
    if (!ok || *lpNumberOfEventsRead == 0u) {
        return ok;
    }

    LastErrorGuard errGuard;

    // Only act when console input is in raw PSReadLine key mode (never interfere with Read-Host / cooked input!)
    DWORD inMode = 0;
    if (!GetConsoleMode(hConsoleInput, &inMode) || (inMode & ENABLE_LINE_INPUT) != 0u) {
        return ok;
    }

    const DWORD nRead = *lpNumberOfEventsRead;
    bool anyKeyDown = false;
    for (DWORD i = 0; i < nRead; ++i) {
        if (lpBuffer[i].EventType == KEY_EVENT && lpBuffer[i].Event.KeyEvent.bKeyDown) {
            anyKeyDown = true;
            break;
        }
    }
    if (!anyKeyDown) return ok;

    AcquireSRWLockExclusive(&g_psrlStateLock);
    for (DWORD i = 0; i < nRead; ++i) {
        if (lpBuffer[i].EventType != KEY_EVENT || !lpBuffer[i].Event.KeyEvent.bKeyDown) continue;
        std::vector<QueuedConsoleInput> prepends;
        ProcessRealConsoleInputLocked(lpBuffer[i], buggy200, enableNfd, prepends);
        if (!prepends.empty()) {
            for (const auto& p : prepends) {
                PushSynthEventLocked(p.rec, p.isSynthetic);
            }
            for (DWORD j = i + 1u; j < nRead; ++j) {
                PushSynthEventLocked(lpBuffer[j], /*isSynthetic=*/false);
            }
            *lpNumberOfEventsRead = i + 1u;
            ReleaseSRWLockExclusive(&g_psrlStateLock);
            return TRUE;
        }
    }
    ReleaseSRWLockExclusive(&g_psrlStateLock);
    return ok;
}

// ============================================================================
// Windows Terminal (WindowsTerminal.exe) ConPTY Input NFD Normalizer Hook
// ============================================================================
static BOOL WINAPI Hook_WtWriteFile(
    HANDLE hFile,
    LPCVOID lpBuffer,
    DWORD nNumberOfBytesToWrite,
    LPDWORD lpNumberOfBytesWritten,
    LPOVERLAPPED lpOverlapped)
{
    if (IsHookProcessTerminating() || !g_origWtWriteFile) {
        return g_origWtWriteFile
            ? g_origWtWriteFile(hFile, lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, lpOverlapped)
            : FALSE;
    }

    // Support BOTH synchronous (lpOverlapped == nullptr) and overlapped (lpOverlapped != nullptr)
    // ConPTY input pipe writes! Windows Terminal's TerminalConnection.dll (`ConptyConnection::WriteInput`)
    // opens the ConPTY pipe with FILE_FLAG_OVERLAPPED and passes a non-null OVERLAPPED on every write!
    if (lpBuffer && nNumberOfBytesToWrite >= 2u && nNumberOfBytesToWrite <= 262144u) {
        const auto* rawBytes = static_cast<const uint8_t*>(lpBuffer);
        // Ultra-fast O(n) pre-filter (~3ns for normal ASCII/NFC/escape writes) BEFORE touching handle type or state
        if (MightContainUtf8OrWin32InputNfd(rawBytes, nNumberOfBytesToWrite)) {
            auto& st = GetHookState();
            if (st.IsDWriteActive() && st.GetNfdRenderMode() != kNfdRenderOff &&
                GetFileType(hFile) == FILE_TYPE_PIPE) {
                std::vector<uint8_t> normalized;
                if (NormalizeTerminalConptyInputNfd(rawBytes, nNumberOfBytesToWrite, normalized) &&
                    !normalized.empty()) {
                    const DWORD normLen = static_cast<DWORD>(normalized.size());
                    DWORD normWritten = 0;
                    BOOL ok = g_origWtWriteFile(
                        hFile, normalized.data(), normLen, &normWritten, lpOverlapped);
                    if (lpOverlapped) {
                        if (!ok && GetLastError() == ERROR_IO_PENDING) {
                            // Wait cleanly for overlapped pipe completion BEFORE `normalized` leaves scope
                            // (prevents any async use-after-free while preserving CancelIoEx error propagation).
                            DWORD ovWritten = 0;
                            if (GetOverlappedResult(hFile, lpOverlapped, &ovWritten, TRUE)) {
                                ok = TRUE;
                                normWritten = ovWritten;
                            }
                        }
                        if (ok) {
                            const DWORD actualWritten = (lpOverlapped->Internal == 0)
                                ? static_cast<DWORD>(lpOverlapped->InternalHigh)
                                : normWritten;
                            if (actualWritten == normLen) {
                                // Report caller's full original byte count so ConptyConnection::WriteInput
                                // & any subsequent GetOverlappedResult never re-send trailing NFD bytes!
                                lpOverlapped->InternalHigh = nNumberOfBytesToWrite;
                                if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = nNumberOfBytesToWrite;
                            } else if (lpNumberOfBytesWritten) {
                                *lpNumberOfBytesWritten = std::min<DWORD>(actualWritten, nNumberOfBytesToWrite);
                            }
                        }
                    } else if (lpNumberOfBytesWritten) {
                        if (ok && normWritten == normLen) {
                            *lpNumberOfBytesWritten = nNumberOfBytesToWrite;
                        } else {
                            *lpNumberOfBytesWritten = std::min<DWORD>(normWritten, nNumberOfBytesToWrite);
                        }
                    }
                    return ok;
                }
            }
        }
    }

    return g_origWtWriteFile(hFile, lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, lpOverlapped);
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
    hookFn("WriteConsoleW",               reinterpret_cast<void*>(&Hook_WriteConsoleW),               reinterpret_cast<void**>(&g_origWriteConsoleW),   g_tgtWriteConsoleW);
    hookFn("WriteFile",                   reinterpret_cast<void*>(&Hook_WriteFile),                   reinterpret_cast<void**>(&g_origWriteFile),       g_tgtWriteFile);
    hookFn("ReadConsoleInputW",           reinterpret_cast<void*>(&Hook_ReadConsoleInputW),           reinterpret_cast<void**>(&g_origReadConsoleInW),  g_tgtReadConsoleInW);
    hookFn("PeekConsoleInputW",           reinterpret_cast<void*>(&Hook_PeekConsoleInputW),           reinterpret_cast<void**>(&g_origPeekConsoleInW),  g_tgtPeekConsoleInW);
    hookFn("GetNumberOfConsoleInputEvents", reinterpret_cast<void*>(&Hook_GetNumberOfConsoleInputEvents), reinterpret_cast<void**>(&g_origGetNumInputEvts), g_tgtGetNumInputEvts);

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
    removeFn(g_tgtGetNumInputEvts);
    removeFn(g_tgtPeekConsoleInW);
    removeFn(g_tgtReadConsoleInW);
    removeFn(g_tgtWriteFile);
    removeFn(g_tgtWriteConsoleW);
    removeFn(g_tgtGetCsbi);
    removeFn(g_tgtSetCursorPos);
    removeFn(g_tgtSetCursorInfo);
}

bool IsPsReadLineConsoleHookInstalled() noexcept {
    return g_psrlHooksInstalled.load(std::memory_order_acquire);
}

bool InstallWindowsTerminalNfdInputHook() {
    if (g_wtNfdHookInstalled.load(std::memory_order_acquire)) {
        return true;
    }
    HMODULE hMod = GetModuleHandleW(L"kernelbase.dll");
    if (!hMod) hMod = GetModuleHandleW(L"kernel32.dll");
    if (!hMod) return false;
    void* fn = reinterpret_cast<void*>(GetProcAddress(hMod, "WriteFile"));
    if (!fn) return false;
    if (MH_CreateHook(fn, reinterpret_cast<void*>(&Hook_WtWriteFile),
                      reinterpret_cast<void**>(&g_origWtWriteFile)) == MH_OK) {
        MH_QueueEnableHook(fn);
        g_tgtWtWriteFile = fn;
        g_wtNfdHookInstalled.store(true, std::memory_order_release);
        return true;
    }
    return false;
}

void UninstallWindowsTerminalNfdInputHook() {
    if (!g_wtNfdHookInstalled.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (g_tgtWtWriteFile) {
        MH_DisableHook(g_tgtWtWriteFile);
        MH_RemoveHook(g_tgtWtWriteFile);
        g_tgtWtWriteFile  = nullptr;
        g_origWtWriteFile = nullptr;
    }
}

bool IsWindowsTerminalNfdInputHookInstalled() noexcept {
    return g_wtNfdHookInstalled.load(std::memory_order_acquire);
}

} // namespace saeot::hook
