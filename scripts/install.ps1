<#
.SYNOPSIS
    새옷 (saeot) 설치 및 Windows 11 자동 시작 등록 스크립트
.NOTES
    실행 권한: ★ 관리자 권한 PowerShell 권장
    - 관리자 권한: 작업 표시줄·탐색기·WinUI/UWP(메모장·설정·터미널)·관리자 앱까지 100% 적용 + 최고 권한 자동 시작 등록
    - 일반 권한:   일반 사용자 앱만 적용 (HKCU\Run 등록)
#>
$ErrorActionPreference = "Stop"
$ScriptDir = $PSScriptRoot
$Root      = Split-Path -Parent $ScriptDir
$DistDir   = if (Test-Path (Join-Path $Root "saeot_cli.exe")) { $Root } else { Join-Path $Root "dist" }
$Cli       = Join-Path $DistDir "saeot_cli.exe"

$IsAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)

Write-Host "=== 새옷 (saeot) 설치 시작 ===" -ForegroundColor Cyan
if ($IsAdmin) {
    Write-Host "[권한] 관리자 권한 확인됨 — 전체 Windows 11 UI(WinUI/UWP/관리자 앱 포함) 적용 모드로 설치합니다." -ForegroundColor Green
} else {
    Write-Host "[권한 경고] 현재 [일반 사용자 권한]입니다." -ForegroundColor Yellow
    Write-Host "  • WinUI/UWP 앱(메모장·설정·터미널)과 관리자 앱까지 모든 UI에 적용하려면" -ForegroundColor Yellow
    Write-Host "    PowerShell을 [관리자 권한으로 실행]한 뒤 이 스크립트를 다시 실행하세요." -ForegroundColor Yellow
    Write-Host "  • 일반 권한으로 계속 설치를 진행합니다 (일반 데스크톱 앱 적용)." -ForegroundColor DarkYellow
}

if (-not (Test-Path $Cli)) {
    throw "빌드된 바이너리(saeot_cli.exe)가 없습니다. 먼저 [일반 권한]으로 scripts\build.ps1 을 실행하세요."
}

# AppContainer (ALL APPLICATION PACKAGES) & LPAC (ALL RESTRICTED APPLICATION PACKAGES) Read+Execute ACL 추가
foreach ($dll in @("saeot_hook64.dll", "saeot_hook32.dll", "saeot_hookarm64.dll")) {
    $dllPath = Join-Path $DistDir $dll
    if (Test-Path $dllPath) {
        icacls $dllPath /grant "*S-1-15-2-1:(RX)" /grant "*S-1-15-2-2:(RX)" | Out-Null
        Write-Host "[ACL] AppContainer + LPAC (S-1-15-2-1 / S-1-15-2-2) 부여 완료: $dll" -ForegroundColor Green
    }
}

# Ensure %ProgramData%\saeot allows standard user settings saves & unified diagnostic logging from hooked/sandboxed apps
$ProgDataDir = Join-Path $env:ProgramData "saeot"
$ProgLogDir  = Join-Path $ProgDataDir "logs"
if (-not (Test-Path $ProgDataDir)) { New-Item -ItemType Directory -Force -Path $ProgDataDir | Out-Null }
if (-not (Test-Path $ProgLogDir))  { New-Item -ItemType Directory -Force -Path $ProgLogDir | Out-Null }
if ($IsAdmin) {
    icacls $ProgDataDir /grant "*S-1-5-32-545:(OI)(CI)M" | Out-Null
    icacls $ProgLogDir  /grant "*S-1-5-32-545:(OI)(CI)M" /grant "*S-1-15-2-1:(OI)(CI)M" /grant "*S-1-15-2-2:(OI)(CI)M" | Out-Null
}

& $Cli install
Write-Host "`n[완료] 트레이 아이콘 색상을 확인하세요: 초록(활성) / 회색(비활성) / 주황(중지)" -ForegroundColor Green
Write-Host "언제든 [Ctrl + Alt + Shift + F12] 또는 scripts\restore-native.ps1 로 즉시 순정 복구할 수 있습니다." -ForegroundColor Yellow
