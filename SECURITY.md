# Security & Trust Policy — saeot (새옷)

## 1. Architecture & Privilege Boundaries

`saeot` is a 100% open-source C++20 Windows 11 font & color emoji rendering engine. Because font rendering on Windows occurs inside individual user-mode processes, `saeot` uses standard Win32 user-mode hooking techniques (`CreateRemoteThread` / `QueueUserAPC`, MinHook on x86/x64, custom inline trampolines on ARM64).

### What `saeot` explicitly DOES NOT do
- **Zero Windows system file modifications**: `C:\Windows\Fonts\*`, `gdi32.dll`, `dwrite.dll`, and OS binaries are never modified, patched, or replaced.
- **Zero kernel drivers**: `saeot` runs strictly in user-mode; no `.sys` kernel driver is installed.
- **Zero kernel sandbox bypasses**: Processes protected by Code Integrity Guard (`MicrosoftSignedOnly` / CIG), `Win32kLockdown`, AppContainer Untrusted integrity, Protected Process Light (PPL), or kernel anti-cheat `ObRegisterCallbacks` handle-stripping are **never bypassed or forced**.
- **Zero telemetry & zero network access in hook DLLs**: `saeot_hook*.dll` has no `winhttp`, `wininet`, or `ws2_32` imports. Only `saeot_tray.exe` and `saeot_cli.exe` perform read-only HTTPS queries to `api.github.com/repos/sky923/saeot/releases` when checking or verifying updates.
- **Zero implicit TLS in injected DLLs**: Prevents loader-lock or implicit `.tls` corruption inside arbitrary host processes.

### Mandatory Excluded Processes
`saeot_svc.exe` permanently excludes 30+ critical Windows OS, security, PPL, and anti-cheat processes (e.g., `csrss.exe`, `lsass.exe`, `winlogon.exe`, `dwm.exe`, `MsMpEng.exe`, `vgc.exe`, `EasyAntiCheat*.exe`, `BEService.exe`, etc.) plus headless CUI/ConPTY processes.

---

## 2. Verifying Release Binaries (Unsigned Builds)

Official releases are currently **not EV code-signed**, which causes Windows SmartScreen warnings and occasional heuristic antivirus false positives. To verify integrity:

1. Check the public [GitHub Actions Build & Release workflow](.github/workflows/build-release.yml) run that generated the release tag.
2. Verify the downloaded installer/ZIP against the release's `SHA256SUMS.txt`:
   ```powershell
   Get-FileHash .\saeot-v1.4.29-experimental-win11-x64-setup.exe -Algorithm SHA256
   ```
3. Or build directly from source with zero external binary blobs:
   ```powershell
   git clone --recursive https://github.com/sky923/saeot.git
   cd saeot
   pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package
   ```

---

## 3. Anti-Cheat & Competitive Gaming Notice

Although `saeot` excludes known anti-cheat services and respects `ObRegisterCallbacks` protections, third-party kernel anti-cheat drivers may evaluate global user-mode injectors strictly. Before launching competitive games protected by Riot Vanguard, EasyAntiCheat, BattlEye, FACEIT AC, or similar kernel anti-cheat software, we recommend pausing or exiting `saeot` (`Ctrl+Alt+Shift+F12` or Tray → *Quit saeot completely*).

---

## 4. Reporting Security Vulnerabilities

If you discover a security vulnerability (such as privilege escalation in the installer/service ACLs, IPC boundary issues, or updater verification flaws):

- Please report privately via **GitHub Security Advisories** (`Security` tab → *Report a vulnerability*) or contact the repository maintainer directly rather than posting exploitable details in public issues.
- Include steps to reproduce, affected version/architecture, and any relevant diagnostic entries.
- Non-security compatibility crashes or rendering glitches can be reported publicly via [GitHub Issues](https://github.com/sky923/saeot/issues).
