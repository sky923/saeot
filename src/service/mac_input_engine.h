#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "../common/saeot_mac_input.h"
#include "../common/saeot_shared.h"
#include <string>

namespace saeot::svc {

// Runtime engine for macOS Special Character shortcuts (WH_KEYBOARD_LL + SendInput UNICODE)
// and macOS-style Subword (CamelCase + symbol) cursor navigation (Win32 Edit fast path +
// UI Automation TextPattern/TextPattern2 worker thread + configurable Ctrl fallback / passthrough).
//
// Safety invariants:
//   1. When BOTH features are OFF, or Saeot is disabled/emergency-killed, or any anti-cheat /
//      protected game is running, WH_KEYBOARD_LL and SetWinEventHook are COMPLETELY UNHOOKED.
//   2. WH_KEYBOARD_LL never calls UIA or slow Win32 APIs directly (zero 300ms timeout risk).
//   3. All synthetic SendInput bursts carry a custom dwExtraInfo marker and MenuMaskKey (0xE8)
//      to prevent recursion and prevent Alt release from focusing menu bars.
class MacInputEngine {
public:
    MacInputEngine();
    ~MacInputEngine();

    MacInputEngine(const MacInputEngine&) = delete;
    MacInputEngine& operator=(const MacInputEngine&) = delete;

    // Reloads mac_input.ini from disk and synchronizes hook/worker lifecycle with Saeot's live state.
    void ReloadAndSync(bool saeotEnabled, bool interactiveDesktopMode);

    // Lightweight periodic anti-cheat & fullscreen-game check (called from service daemon loop).
    void PeriodicSafetyCheck(bool saeotEnabled, bool interactiveDesktopMode);

    // Immediately unhooks everything and joins worker threads (safe to call repeatedly).
    void Stop();

    bool IsHookActive() const noexcept;
    bool IsSuspendedForAntiCheat() const noexcept;

    // Populates live runtime state, last SetWindowsHookExW error (if any), and blocking process name (if paused).
    void GetRuntimeStatus(
        SaeotMacInputRuntimeState& outState,
        DWORD& outLastError,
        std::wstring& outBlockerProc) const;

private:
    struct Impl;
    Impl* m_impl = nullptr;
};

} // namespace saeot::svc
