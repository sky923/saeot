<#
.SYNOPSIS
    [긴급 최후 수단] saeot 바이너리 없이도 100% Windows 11 순정 폰트 렌더링으로 복구하는 독립 스크립트
.DESCRIPTION
    - 실행 중인 모든 saeot (및 구버전 WinFont) 프로세스 종료
    - 예약된 시작 작업 및 HKCU\Run 항목 삭제
    - 백업된 순정 ClearType 레지스트리(또는 Windows 11 기본 ClearType) 복원
    - 시스템 전체 폰트 리프레시 브로드캐스트
#>
$ErrorActionPreference = "Continue"
Write-Host "=== [saeot Emergency Recovery] Windows 11 순정 폰트 렌더링 복구 ===" -ForegroundColor Yellow

# 1. 모든 saeot / 구버전 WinFont 프로세스 중지
foreach ($proc in @("saeot_helper32", "saeot_svc", "saeot_tray", "winfont_helper32", "winfont_svc", "winfont_tray")) {
    Stop-Process -Name $proc -Force -ErrorAction SilentlyContinue
}

# 2. 자동 시작 작업 및 레지스트리 제거
schtasks /Delete /F /TN "saeot\SaeotService" 2>$null | Out-Null
schtasks /Delete /F /TN "saeot\SaeotTray" 2>$null | Out-Null
schtasks /Delete /F /TN "WinFont\WinFontService" 2>$null | Out-Null
schtasks /Delete /F /TN "WinFont\WinFontTray" 2>$null | Out-Null
foreach ($rk in @("SaeotService", "SaeotTray", "WinFontService", "WinFontTray")) {
    Remove-ItemProperty -Path "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run" -Name $rk -ErrorAction SilentlyContinue
}

# 3. Windows 11 순정 ClearType + Avalon.Graphics 설정 복원 (백업 파일 우선, 없으면 Windows 11 기본값)
$BackupIni = Join-Path $env:LOCALAPPDATA "saeot\native_registry_backup.ini"
if (-not (Test-Path $BackupIni)) {
    $BackupIni = Join-Path $env:ProgramData "saeot\native_registry_backup.ini"
}
if (-not (Test-Path $BackupIni)) {
    $BackupIni = Join-Path $env:ProgramData "WinFont\native_registry_backup.ini"
}
$FontSmoothing = "2"
$FontSmoothingType = 2
$FontSmoothingGamma = 1200
$FontSmoothingOrientation = 1

$AvalonSections = @{}
$AvalonDisplays = @()
$WindowMetricsSec = @{}
$FontSubstitutesSec = @{}
function Decode-IniUnicode([string]$s) {
    if ([string]::IsNullOrEmpty($s)) { return $s }
    return [regex]::Replace($s, '\\u([0-9A-Fa-f]{4})', { param($m) [string][char][convert]::ToInt32($m.Groups[1].Value, 16) })
}
if (Test-Path $BackupIni) {
    $curSec = ""
    Get-Content $BackupIni | ForEach-Object {
        $line = $_.Trim()
        if ($line -match "^\[(.+)\]$") {
            $curSec = $Matches[1].Trim()
            if (-not $AvalonSections.ContainsKey($curSec)) { $AvalonSections[$curSec] = @{} }
        } elseif ($line -match "^([^=]+)=(.*)$") {
            $k = $Matches[1].Trim()
            $v = $Matches[2].Trim()
            if ($curSec -eq "Desktop") {
                if ($k -eq "FontSmoothing")            { $FontSmoothing = $v }
                if ($k -eq "FontSmoothingType")        { $FontSmoothingType = [int]$v }
                if ($k -eq "FontSmoothingGamma")       { $FontSmoothingGamma = [int]$v }
                if ($k -eq "FontSmoothingOrientation") { $FontSmoothingOrientation = [int]$v }
            } elseif ($curSec -eq "Avalon" -and $k -eq "Displays") {
                $AvalonDisplays = $v.Split(",") | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne "" }
            } elseif ($curSec.StartsWith("Avalon_")) {
                $AvalonSections[$curSec][$k] = $v
            } elseif ($curSec -eq "WindowMetrics") {
                $WindowMetricsSec[$k] = Decode-IniUnicode $v
            } elseif ($curSec -eq "FontSubstitutes") {
                $FontSubstitutesSec[$k] = Decode-IniUnicode $v
            }
        }
    }
    Write-Host "[OK] 백업된 순정 레지스트리 설정을 불러왔습니다." -ForegroundColor Green
}

$AvalonVals = @("GammaLevel", "EnhancedContrastLevel", "GrayscaleEnhancedContrastLevel", "ClearTypeLevel", "PixelStructure", "TextContrastLevel")
foreach ($disp in $AvalonDisplays) {
    $secName = "Avalon_$disp"
    $regPath = "HKCU:\Software\Microsoft\Avalon.Graphics\$disp"
    if ($AvalonSections.ContainsKey($secName) -and $AvalonSections[$secName]["BackedUp"] -eq "1") {
        $sec = $AvalonSections[$secName]
        if ($sec["Existed"] -eq "1") {
            if (-not (Test-Path $regPath)) { New-Item -Path $regPath -Force | Out-Null }
            foreach ($vn in $AvalonVals) {
                if ($sec["Has_$vn"] -eq "1") {
                    Set-ItemProperty -Path $regPath -Name $vn -Value ([int]$sec[$vn]) -Type DWord -ErrorAction SilentlyContinue
                } else {
                    Remove-ItemProperty -Path $regPath -Name $vn -ErrorAction SilentlyContinue
                }
            }
        } elseif (Test-Path $regPath) {
            foreach ($vn in $AvalonVals) {
                Remove-ItemProperty -Path $regPath -Name $vn -ErrorAction SilentlyContinue
            }
            $props = Get-ItemProperty -Path $regPath -ErrorAction SilentlyContinue
            if ($props -and ($props.PSObject.Properties | Where-Object { $_.Name -notlike "PS*" }).Count -eq 0) {
                Remove-Item -Path $regPath -Force -ErrorAction SilentlyContinue
            }
        }
    }
}

# Sanitize FontSmoothing values so invalid 0/out-of-range contrast can never crash Java/JetBrains Swing apps
if ($FontSmoothingType -ne 1 -and $FontSmoothingType -ne 2) { $FontSmoothingType = 2 }
if ($FontSmoothingGamma -lt 1000 -or $FontSmoothingGamma -gt 2200) { $FontSmoothingGamma = 1200 }
if ($FontSmoothingOrientation -ne 0 -and $FontSmoothingOrientation -ne 1) { $FontSmoothingOrientation = 1 }

$DesktopKey = "HKCU:\Control Panel\Desktop"
Set-ItemProperty -Path $DesktopKey -Name "FontSmoothing" -Value $FontSmoothing
Set-ItemProperty -Path $DesktopKey -Name "FontSmoothingType" -Value $FontSmoothingType -Type DWord
Set-ItemProperty -Path $DesktopKey -Name "FontSmoothingGamma" -Value $FontSmoothingGamma -Type DWord
Set-ItemProperty -Path $DesktopKey -Name "FontSmoothingOrientation" -Value $FontSmoothingOrientation -Type DWord

# 3b. "Saeot Symbols" 임시 심볼 폰트, Excel COM Add-in, 손상된 Office 폰트 비트맵 캐시(fbc*.tmp) 및 HKCU 섀도우 미러 / FontLink 항목 정리
Remove-Item -Path "HKCU:\Software\Microsoft\Office\Excel\Addins\Saeot.ExcelFontAddin" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "HKCU:\Software\WOW6432Node\Microsoft\Office\Excel\Addins\Saeot.ExcelFontAddin" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "HKCU:\Software\Classes\CLSID\{8E4A9D3F-6B2C-4F18-9A7D-3C5E1B82F401}" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "HKCU:\Software\Classes\WOW6432Node\CLSID\{8E4A9D3F-6B2C-4F18-9A7D-3C5E1B82F401}" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "HKCU:\Software\Classes\Saeot.ExcelFontAddin" -Recurse -Force -ErrorAction SilentlyContinue
Get-ChildItem "$env:APPDATA\Microsoft\Office\fbc*.tmp" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
Remove-ItemProperty -Path "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts" -Name "Saeot Symbols (TrueType)" -ErrorAction SilentlyContinue
try {
    $cuFontsKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey("SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts", $true)
    if ($cuFontsKey) {
        foreach ($vName in @($cuFontsKey.GetValueNames())) {
            $valStr = [string]$cuFontsKey.GetValue($vName, "")
            if ($vName -eq "Saeot Symbols (TrueType)" -or
                $vName -match "[\(\[]saeot[\)\]]" -or
                $valStr -match "\\saeot\\(sym_fonts|fonts)\\" -or
                $valStr -match "saeot_symbols\.ttf") {
                $cuFontsKey.DeleteValue($vName, $false)
            }
        }
        $cuFontsKey.Close()
    }
} catch {}
$FontLinkPath = "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink"
if (Test-Path $FontLinkPath) {
    $flProps = Get-ItemProperty -Path $FontLinkPath -ErrorAction SilentlyContinue
    if ($flProps) {
        foreach ($p in $flProps.PSObject.Properties) {
            if ($p.Name -like "PS*") { continue }
            if ($p.Value -is [string[]]) {
                $filtered = @($p.Value | Where-Object { $_ -notmatch "saeot_symbols\.ttf" })
                if ($filtered.Count -ne $p.Value.Count) {
                    Set-ItemProperty -Path $FontLinkPath -Name $p.Name -Value $filtered -Type MultiString -ErrorAction SilentlyContinue
                }
            }
        }
    }
}

# 3c. 백업된 레거시 Windows UI 폰트 매핑(HKLM FontSubstitutes) 복원
$LegacyRebootHint = $false
if ($FontSubstitutesSec["BackedUp"] -eq "1") {
    $subCount = [int]($FontSubstitutesSec["Count"])
    $subPath = "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontSubstitutes"
    for ($i = 0; $i -lt $subCount; $i++) {
        $kName = $FontSubstitutesSec["Key_$i"]
        if ([string]::IsNullOrWhiteSpace($kName)) { continue }
        $hadVal = ($FontSubstitutesSec["Has_$i"] -eq "1")
        if ($hadVal) {
            Set-ItemProperty -Path $subPath -Name $kName -Value $FontSubstitutesSec["Val_$i"] -Type String -ErrorAction SilentlyContinue
        } else {
            Remove-ItemProperty -Path $subPath -Name $kName -ErrorAction SilentlyContinue
        }
        $LegacyRebootHint = $true
    }
}

# 4. Win32 SystemParametersInfo 즉시 적용 (ClearType + 백업된 WindowMetrics 폰트)
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class SaeotNativeRestore {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct LOGFONTW {
        public int lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
        public byte lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string lfFaceName;
    }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct NONCLIENTMETRICSW {
        public uint cbSize;
        public int iBorderWidth, iScrollWidth, iScrollHeight, iCaptionWidth, iCaptionHeight;
        public LOGFONTW lfCaptionFont;
        public int iSmCaptionWidth, iSmCaptionHeight;
        public LOGFONTW lfSmCaptionFont;
        public int iMenuWidth, iMenuHeight;
        public LOGFONTW lfMenuFont;
        public LOGFONTW lfStatusFont;
        public LOGFONTW lfMessageFont;
        public int iPaddedBorderWidth;
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool SystemParametersInfo(uint uiAction, uint uiParam, IntPtr pvParam, uint fWinIni);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool SystemParametersInfo(uint uiAction, uint uiParam, ref NONCLIENTMETRICSW pvParam, uint fWinIni);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool SystemParametersInfo(uint uiAction, uint uiParam, ref LOGFONTW pvParam, uint fWinIni);
    [DllImport("user32.dll", SetLastError = true)]
    public static extern IntPtr SendMessageTimeout(IntPtr hWnd, uint Msg, UIntPtr wParam, IntPtr lParam, uint fuFlags, uint uTimeout, out UIntPtr lpdwResult);
    public static void RestoreWindowMetrics(string cap, byte capCs, string smCap, byte smCapCs, string menu, byte menuCs, string status, byte statusCs, string msg, byte msgCs, string icon, byte iconCs) {
        const uint SPI_GETNONCLIENTMETRICS = 0x0029;
        const uint SPI_SETNONCLIENTMETRICS = 0x002A;
        const uint SPI_GETICONTITLELOGFONT = 0x001F;
        const uint SPI_SETICONTITLELOGFONT = 0x0022;
        const uint SPIF_UPDATEINIFILE = 0x01;
        const uint SPIF_SENDCHANGE = 0x02;
        var ncm = new NONCLIENTMETRICSW();
        ncm.cbSize = (uint)Marshal.SizeOf(typeof(NONCLIENTMETRICSW));
        if (SystemParametersInfo(SPI_GETNONCLIENTMETRICS, ncm.cbSize, ref ncm, 0)) {
            if (!string.IsNullOrEmpty(cap))    { ncm.lfCaptionFont.lfFaceName = cap;       ncm.lfCaptionFont.lfCharSet = capCs; }
            if (!string.IsNullOrEmpty(smCap))  { ncm.lfSmCaptionFont.lfFaceName = smCap;   ncm.lfSmCaptionFont.lfCharSet = smCapCs; }
            if (!string.IsNullOrEmpty(menu))   { ncm.lfMenuFont.lfFaceName = menu;         ncm.lfMenuFont.lfCharSet = menuCs; }
            if (!string.IsNullOrEmpty(status)) { ncm.lfStatusFont.lfFaceName = status;     ncm.lfStatusFont.lfCharSet = statusCs; }
            if (!string.IsNullOrEmpty(msg))    { ncm.lfMessageFont.lfFaceName = msg;       ncm.lfMessageFont.lfCharSet = msgCs; }
            SystemParametersInfo(SPI_SETNONCLIENTMETRICS, ncm.cbSize, ref ncm, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        }
        var ilf = new LOGFONTW();
        uint ilfSize = (uint)Marshal.SizeOf(typeof(LOGFONTW));
        if (!string.IsNullOrEmpty(icon) && SystemParametersInfo(SPI_GETICONTITLELOGFONT, ilfSize, ref ilf, 0)) {
            ilf.lfFaceName = icon;
            ilf.lfCharSet = iconCs;
            SystemParametersInfo(SPI_SETICONTITLELOGFONT, ilfSize, ref ilf, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        }
    }
    public static void Apply(bool smooth, int type, int gamma, int orient) {
        const uint SPI_SETFONTSMOOTHING = 0x004B;
        const uint SPI_SETFONTSMOOTHINGTYPE = 0x200B;
        const uint SPI_SETFONTSMOOTHINGCONTRAST = 0x200D;
        const uint SPI_SETFONTSMOOTHINGORIENTATION = 0x2013;
        const uint SPIF_UPDATEINIFILE = 0x01;
        const uint SPIF_SENDCHANGE = 0x02;
        const uint WM_FONTCHANGE = 0x001D;
        const uint SMTO_ABORTIFHUNG = 0x0002;
        if (type != 1 && type != 2) type = 2;
        if (gamma < 1000 || gamma > 2200) gamma = 1200;
        if (orient != 0 && orient != 1) orient = 1;
        SystemParametersInfo(SPI_SETFONTSMOOTHINGCONTRAST, 0, new IntPtr(gamma), SPIF_UPDATEINIFILE);
        SystemParametersInfo(SPI_SETFONTSMOOTHINGORIENTATION, 0, new IntPtr(orient), SPIF_UPDATEINIFILE);
        SystemParametersInfo(SPI_SETFONTSMOOTHINGTYPE, 0, new IntPtr(type), SPIF_UPDATEINIFILE);
        SystemParametersInfo(SPI_SETFONTSMOOTHING, smooth ? 1u : 0u, IntPtr.Zero, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        UIntPtr res;
        SendMessageTimeout(new IntPtr(-1), WM_FONTCHANGE, UIntPtr.Zero, IntPtr.Zero, SMTO_ABORTIFHUNG, 500, out res);
    }
}
"@

if ($WindowMetricsSec["BackedUp"] -eq "1") {
    [SaeotNativeRestore]::RestoreWindowMetrics(
        $WindowMetricsSec["CaptionFace"],   [byte]([int]($WindowMetricsSec["CaptionCharSet"])),
        $WindowMetricsSec["SmCaptionFace"], [byte]([int]($WindowMetricsSec["SmCaptionCharSet"])),
        $WindowMetricsSec["MenuFace"],      [byte]([int]($WindowMetricsSec["MenuCharSet"])),
        $WindowMetricsSec["StatusFace"],    [byte]([int]($WindowMetricsSec["StatusCharSet"])),
        $WindowMetricsSec["MessageFace"],   [byte]([int]($WindowMetricsSec["MessageCharSet"])),
        $WindowMetricsSec["IconFace"],      [byte]([int]($WindowMetricsSec["IconCharSet"]))
    )
    $LegacyRebootHint = $true
}
[SaeotNativeRestore]::Apply($FontSmoothing -ne "0", $FontSmoothingType, $FontSmoothingGamma, $FontSmoothingOrientation)

Write-Host "[OK] Windows 순정 폰트 렌더링 복구 완료!" -ForegroundColor Green
if ($LegacyRebootHint) {
    Write-Host "[!] 레거시 Windows UI 시스템 폰트(WindowMetrics / FontSubstitutes)가 원복되었습니다. 완전한 복원을 위해 PC를 다시 시작해 주세요." -ForegroundColor Yellow
} else {
    Write-Host "이미 열려 있던 일부 앱은 창을 새로고침하거나 재실행하면 100% 순정으로 표시됩니다." -ForegroundColor Cyan
}
