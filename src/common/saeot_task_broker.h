#pragma once

#include <string>

namespace saeot {

// Returns the canonical SID string (e.g. "S-1-5-21-...") of the current process token user.
std::wstring GetCurrentProcessUserSidString();

// Builds the least-privilege SDDL for \saeot\SaeotService:
//  - SYSTEM (SY) and Builtin Administrators (BA): Full Access (FA)
//  - Installing interactive user SID: Read + Execute ONLY (GRGX, strictly NO Write/Modify)
// Allows non-elevated Medium-IL saeot_tray.exe / saeot_cli.exe to trigger the pre-approved
// elevated engine via IRegisteredTask::Run() with ZERO UAC prompts and ZERO escalation surface.
std::wstring BuildSaeotServiceTaskSddl(const std::wstring& userSid);

// Registers (or updates) \saeot\SaeotService (TASK_RUNLEVEL_HIGHEST + per-user GRGX SDDL)
// and \saeot\SaeotTray (TASK_RUNLEVEL_LUA) via Windows Task Scheduler 2.0 COM API.
// Both tasks disable battery restrictions and the default 72-hour execution kill limit.
bool RegisterSaeotScheduledTasks(
    const std::wstring& svcExePath,
    const std::wstring& trayExePath,
    bool* outSvcOk = nullptr,
    bool* outTrayOk = nullptr);

// Triggers \saeot\SaeotService via COM IRegisteredTask::Run() ONLY IF the task exists,
// runs at TASK_RUNLEVEL_HIGHEST, and its ExecAction path matches expectedSvcExePath.
bool StartRegisteredSaeotServiceTask(const std::wstring& expectedSvcExePath);

// Triggers \saeot\SaeotTray via COM IRegisteredTask::Run() ONLY IF its ExecAction path
// matches expectedTrayExePath (used by elevated setup/CLI so tray starts cleanly at Medium IL).
bool StartRegisteredSaeotTrayTask(const std::wstring& expectedTrayExePath);

// Removes \saeot\SaeotService, \saeot\SaeotTray, legacy WinFont tasks, and empty \saeot folder.
void UnregisterSaeotScheduledTasks();

} // namespace saeot
