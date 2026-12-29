#pragma once

#include "saeot_shared.h"
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// Severity / intent level for AI-parseable JSONL diagnostic events.
// - Attempt: saeot attempted to inject/attach/initialize rendering for a process
// - Info:    successful attachment, clean expected bypass, or lifecycle milestone
// - Warn:    recoverable rendering failure or unexpected fallback (e.g., font extraction failed)
// - Error:   concrete failure (injection error, loader-lock timeout, hook init failure, APC error)
// - Fault:   hardware/SEH exception caught inside a hook (circuit breaker tripped)
enum class DiagLevel : LONG {
    Attempt = 0,
    Info    = 1,
    Warn    = 2,
    Error   = 3,
    Fault   = 4,
};

// Optional process context when logging on behalf of a target process (e.g. from saeot_svc / helper32).
// If pid == 0, LogDiagEvent fills this automatically from the current process (cached once).
struct DiagProcessInfo {
    DWORD        pid       = 0;
    std::wstring proc;        // Executable basename (e.g. L"notepad.exe")
    std::wstring path;        // Full executable path
    std::wstring arch;        // L"x64", L"x86", L"arm64", or L"unknown"
    std::wstring subsystem;   // L"GUI", L"CUI", or L"UNKNOWN"
    int          sandboxed = -1; // -1=unknown, 0=no, 1=yes (AppContainer/LowIL)
    int          cig       = -1; // -1=unknown, 0=no, 1=yes (Code Integrity Guard)
    uint32_t     modules   = 0;  // FontModuleFlags bitmask (optional)
};

struct DiagEvent {
    DiagLevel       level         = DiagLevel::Info;
    const wchar_t*  category      = L"CORE";   // e.g. L"INJECT", L"EARLY_APC", L"HOOK_INIT", L"GDI", L"DWRITE", L"D2D", L"GDIPLUS", L"TITLEBAR", L"ENGINE", L"FAULT"
    const wchar_t*  event         = L"event";  // Machine-readable snake_case identifier
    const wchar_t*  site          = L"";       // Function / hook site name
    std::wstring    detail;                    // Concise, self-explanatory diagnosis & AI-actionable hint
    DWORD           win32Error    = 0;
    HRESULT         hresult       = 0;
    DWORD           exceptionCode = 0;
    bool            countsAsFailure = false;   // If true (or level >= Warn by default via helper), notifies Settings UI
    const DiagProcessInfo* target = nullptr;   // Optional target process info (for injector/service logs)
};

// Parsed failure entry surfaced to Settings UI and CLI (`saeot_cli logs`).
struct DiagFailureRecord {
    std::wstring ts;
    std::wstring level;
    std::wstring category;
    std::wstring event;
    DWORD        pid       = 0;
    std::wstring proc;
    std::wstring path;
    std::wstring arch;
    DWORD        win32Error    = 0;
    std::wstring hresultHex;
    std::wstring exceptionHex;
    std::wstring site;
    std::wstring detail;
};

// User-friendly diagnosis & error-code explanation surfaced in Settings UI and CLI.
struct DiagUserExplanation {
    std::wstring codeLabel;     // Compact code badge (e.g. L"Win32 5 (ACCESS_DENIED)", L"SEH 0xC0000005")
    std::wstring codeExplain;   // Plain-language explanation of the Win32 / HRESULT / SEH error code
    std::wstring summary;       // Concise 1-line summary for the table column
    std::wstring causeExplain;  // Plain-language explanation of why this failure occurred
    std::wstring actionHint;    // Recommended next step for the user
};

// Returns the diagnostic JSONL log directory (%ProgramData%\saeot\logs) and file paths:
// - GetSaeotDiagLogPath():   full chronological trace (ATTEMPT + INFO + WARN + ERROR + FAULT)
// - GetSaeotErrorLogPath():  dedicated problems-only log (WARN + ERROR + FAULT)
std::wstring GetSaeotDiagLogDir();
std::wstring GetSaeotDiagLogPath();
std::wstring GetSaeotErrorLogPath();
// Returns per-user fallback paths (%LOCALAPPDATA%\saeot\logs\...) when ProgramData is unwritable.
std::wstring GetSaeotUserFallbackDiagLogPath();
std::wstring GetSaeotUserFallbackErrorLogPath();

// Produces a plain-language explanation of a failure record and its OS error code(s) for end users.
DiagUserExplanation ExplainDiagFailureForUser(const DiagFailureRecord& rec, const std::wstring& langCode);
DiagUserExplanation ExplainDiagFailureForUser(const DiagFailureRecord& rec, bool korean);

// Ensures %ProgramData%\saeot\logs exists and grants Users + AppContainer/LPAC write access
// so non-elevated and sandboxed hooked apps can append to the unified diagnostic JSONL log.
bool EnsureDiagLogDirectoryAcl();

// Formats current process architecture string (L"x64" / L"x86" / L"arm64").
const wchar_t* GetCurrentBuildArchName() noexcept;

// Builds a DiagProcessInfo snapshot for the current process (fast cached path).
const DiagProcessInfo& GetCurrentProcessDiagInfo();

// Appends a single structured JSONL event to saeot_diag.jsonl (with 4 MB rotation).
// If ev.countsAsFailure is true (or ev.level >= DiagLevel::Error), also propagates
// failure notification telemetry into SharedControlHandle (if writable) so the Settings UI
// immediately detects and alerts the user.
bool LogDiagEvent(const DiagEvent& ev, SharedControlHandle* optShared = nullptr);

// Deduplicated variant for hot rendering paths (GDI / DirectWrite / D2D / GDI+ / Titlebar):
// logs each unique (category, event, site, detail) at most once per process to avoid disk/CPU spam.
bool LogDiagEventOnce(const DiagEvent& ev, SharedControlHandle* optShared = nullptr);

// Convenience helpers for the two core logging cases:
//  1) Recording a rendering/injection attempt on a process
bool LogRenderAttempt(
    const wchar_t* category,
    const wchar_t* event,
    const wchar_t* site,
    const std::wstring& detail,
    const DiagProcessInfo* target = nullptr,
    SharedControlHandle* optShared = nullptr);

//  2) Recording a rendering/injection/hook failure or fault (countsAsFailure = true)
bool LogRenderFailure(
    DiagLevel level,
    const wchar_t* category,
    const wchar_t* event,
    const wchar_t* site,
    const std::wstring& detail,
    DWORD win32Error = 0,
    HRESULT hr = 0,
    DWORD exceptionCode = 0,
    const DiagProcessInfo* target = nullptr,
    SharedControlHandle* optShared = nullptr,
    bool deduplicate = false);

// Scans the diagnostic JSONL log(s) and returns up to `maxEntries` most recent WARN/ERROR/FAULT records
// (newest first), plus the total failure count found across the active log file(s).
size_t ReadRecentDiagFailures(
    size_t maxEntries,
    std::vector<DiagFailureRecord>& outRecords,
    size_t* outTotalFailures = nullptr);

// Lightweight file-change signature (combined size + last-write-time across primary and user fallback logs)
// used by the Settings UI timer to detect failures written by read-only/sandboxed processes.
uint64_t GetDiagLogsChangeSignature();

// Clears diagnostic JSONL logs (primary + fallback) and resets in-process dedup cache.
bool ClearDiagLogs();

// Clears in-process deduplication cache (used by unit tests).
void ResetDiagDedupCache();

// Builds a canonical system-notification deduplication key:
//   "<category_lower>|<event_lower>|<proc_basename_lower>"
// Ensures repeated errors of the same type on the same process kind (across retries,
// multiple instances, or relaunches) trigger a system notification at most once.
std::wstring BuildDiagNotificationDedupKey(
    const std::wstring& category,
    const std::wstring& eventName,
    const std::wstring& procName);

// Returns true if this diagnostic error is a target-process-scoped compatibility/injection/hook
// failure (such as INJECT/load_library_returned_null) where offering a one-click button to add
// the target process to both Rendering & macOS Shortcut exclusion lists is actionable.
bool IsActionableProcessExclusionDiagError(const DiagFailureRecord& rec);

} // namespace saeot
