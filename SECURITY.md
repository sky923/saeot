# Security & Trust Policy — saeot (새옷)

## 1. Architecture & Privilege Boundaries

`saeot` is an open-source C++20 font and color emoji rendering engine for Windows 10 / 11. Because Windows renders fonts inside user-mode processes, `saeot` uses Win32 user-mode hooking (`CreateRemoteThread`/`QueueUserAPC`, MinHook on x86/x64, inline trampolines on ARM64).

### Explicit Non-Goals & Guarantees
- **Zero OS file modifications**: `C:\Windows\Fonts\*`, `gdi32.dll`, `dwrite.dll`, and OS binaries remain untouched.
- **Zero kernel drivers**: Strictly user-mode; no `.sys` driver is installed.
- **Zero sandbox bypasses**: Never bypasses CIG (`MicrosoftSignedOnly`), ACG (`ProhibitDynamicCode`), `Win32kLockdown`, Untrusted AppContainer, PPL, or anti-cheat `ObRegisterCallbacks`.
- **Zero telemetry**: `saeot_hook*.dll` has no `winhttp`, `wininet`, or `ws2_32` imports. Only `saeot_tray.exe` and `saeot_cli.exe` query `api.github.com/repos/sky923/saeot/releases` for SHA-256 verified updates.
- **Zero implicit TLS in hook DLLs**: Avoids loader-lock or `.tls` issues inside host processes.

### Mandatory Exclusions
`saeot_svc.exe` excludes 30+ critical OS, security, PPL, and anti-cheat processes (`csrss.exe`, `lsass.exe`, `winlogon.exe`, `dwm.exe`, `MsMpEng.exe`, `vgc.exe`, `EasyAntiCheat*.exe`, `BEService.exe`, etc.) plus headless CUI/ConPTY processes.

---

## 2. Verifying Release Binaries (Unsigned Builds)

Official releases are not EV code-signed, so SmartScreen or heuristic AV may warn. To verify:

1. Review the public [GitHub Actions workflow](.github/workflows/build-release.yml) run for the release tag.
2. Check the SHA-256 digest against `SHA256SUMS.txt`:
   ```powershell
   Get-FileHash .\saeot-v2.9.2-win11-x64-setup.exe -Algorithm SHA256
   ```
3. Or build from source:
   ```powershell
   git clone --recursive https://github.com/sky923/saeot.git
   cd saeot
   pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package
   ```

---

## 3. Anti-Cheat & Competitive Gaming

Although `saeot` excludes known anti-cheat services and respects `ObRegisterCallbacks`, kernel anti-cheat drivers treat global injectors strictly. Pause or exit `saeot` (`Ctrl+Alt+Shift+F12` or Tray → *Quit saeot completely*) before competitive games (Vanguard, EAC, BattlEye, FACEIT).

---

## 4. Reporting Vulnerabilities

Report security issues (privilege escalation, ACL/IPC flaws, updater verification) privately via **GitHub Security Advisories** (`Security` → *Report a vulnerability*) with repro steps, version, and architecture.

Report non-security rendering or compatibility bugs via [GitHub Issues](https://github.com/sky923/saeot/issues).

---

*Copyright © 2026-2027 sky923 (saeot) · MIT License*
