<#
.SYNOPSIS
    새옷 (saeot) Windows 10/11 빌드 환경 자동 점검 및 구성 스크립트 (x86 / x64 / ARM64)
.DESCRIPTION
    소스코드를 clone한 사용자가 Windows 10 (1809+) / Windows 11 환경에서 x86, x64, ARM64 전체 아키텍처를
    바로 빌드할 수 있도록 필수 도구(Visual Studio MSVC x64/x86/ARM64, Windows 11 SDK,
    CMake, Ninja, Git)를 점검하고 누락된 항목 설치를 안내하거나 자동 설치합니다.
.PARAMETER InstallMissing
    누락된 도구(CMake, Ninja, VS Build Tools x64/x86/ARM64)를 winget/vs_installer로 자동 설치합니다.
.NOTES
    실행 권한: 점검만 수행 시 일반 권한 / -InstallMissing 사용 시 관리자 권한 권장
#>
param(
    [switch]$InstallMissing
)

$ErrorActionPreference = "Stop"

Write-Host "========================================================================" -ForegroundColor Cyan
Write-Host "  새옷 (saeot) — Windows 10/11 빌드 환경 점검 (x86 / x64 / ARM64)" -ForegroundColor Cyan
Write-Host "========================================================================" -ForegroundColor Cyan

# 1. Windows 10 (1809+) / Windows 11 OS Check
$osVer = [System.Environment]::OSVersion.Version
Write-Host "[OS] Windows $($osVer.Major).$($osVer.Minor) Build $($osVer.Build)" -ForegroundColor White
if ($osVer.Build -lt 17763) {
    Write-Host "  [경고] Windows 10 1809 (Build 17763+) 또는 Windows 11 환경이 필요합니다." -ForegroundColor Yellow
}

# 2. Check Git, CMake, Ninja
function Check-Tool($Name, $WingetId) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) {
        Write-Host "[OK] $Name 발견: $($cmd.Source)" -ForegroundColor Green
        return $true
    }
    Write-Host "[누락] $Name 이(가) PATH에 없습니다." -ForegroundColor Yellow
    if ($InstallMissing -and $WingetId) {
        Write-Host "  -> winget으로 $WingetId 설치 중..." -ForegroundColor Cyan
        winget install --id $WingetId --exact --accept-source-agreements --accept-package-agreements
    }
    return $false
}

$hasGit   = Check-Tool "git"   "Git.Git"
$hasCmake = Check-Tool "cmake" "Kitware.CMake"
$hasNinja = Check-Tool "ninja" "Ninja-build.Ninja"

# 3. Locate Visual Studio / Build Tools via vswhere or standard paths
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
}
if (-not $vsPath) {
    $devCmd = Get-ChildItem "C:\Program Files\Microsoft Visual Studio" -Recurse -Filter "VsDevCmd.bat" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($devCmd) { $vsPath = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $devCmd.FullName)) }
}

$hasX64 = $false; $hasX86 = $false; $hasArm64 = $false
if ($vsPath) {
    Write-Host "[OK] Visual Studio 발견: $vsPath" -ForegroundColor Green
    $msvcRoot = Join-Path $vsPath "VC\Tools\MSVC"
    if (Test-Path $msvcRoot) {
        $latestMsvc = Get-ChildItem $msvcRoot -Directory | Sort-Object Name -Descending | Select-Object -First 1
        if ($latestMsvc) {
            $binHost = Join-Path $latestMsvc.FullName "bin\Hostx64"
            if (-not (Test-Path $binHost)) { $binHost = Join-Path $latestMsvc.FullName "bin\Hostarm64" }
            $hasX64   = Test-Path (Join-Path $binHost "x64\cl.exe")
            $hasX86   = Test-Path (Join-Path $binHost "x86\cl.exe")
            $hasArm64 = Test-Path (Join-Path $binHost "arm64\cl.exe")
        }
    }
    Write-Host ("  - MSVC x64   컴파일러: " + $(if ($hasX64)   { "설치됨 [OK]" } else { "미설치" })) -ForegroundColor $(if ($hasX64)   { "Green" } else { "Yellow" })
    Write-Host ("  - MSVC x86   컴파일러: " + $(if ($hasX86)   { "설치됨 [OK]" } else { "미설치" })) -ForegroundColor $(if ($hasX86)   { "Green" } else { "Yellow" })
    Write-Host ("  - MSVC ARM64 컴파일러: " + $(if ($hasArm64) { "설치됨 [OK]" } else { "미설치" })) -ForegroundColor $(if ($hasArm64) { "Green" } else { "Yellow" })

    if (-not $hasArm64 -and $InstallMissing) {
        $vsInstaller = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vs_installer.exe"
        if (Test-Path $vsInstaller) {
            Write-Host "  -> Visual Studio Installer로 ARM64 C++ 빌드 도구(Microsoft.VisualStudio.Component.VC.Tools.ARM64) 추가 중..." -ForegroundColor Cyan
            & $vsInstaller modify --installPath "$vsPath" --add Microsoft.VisualStudio.Component.VC.Tools.ARM64 --add Microsoft.VisualStudio.Component.VC.CMake.Project --passive --norestart
        }
    }
} else {
    Write-Host "[누락] Visual Studio 2022/18 또는 Visual Studio Build Tools가 설치되어 있지 않습니다." -ForegroundColor Red
    if ($InstallMissing) {
        Write-Host "  -> winget으로 Visual Studio Build Tools (x64 + x86 + ARM64 + Windows 11 SDK + CMake) 설치 중..." -ForegroundColor Cyan
        winget install --id Microsoft.VisualStudio.2022.BuildTools --exact --accept-source-agreements --accept-package-agreements --override "--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.VC.Tools.ARM64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --add Microsoft.VisualStudio.Component.VC.CMake.Project"
    } else {
        Write-Host "  설치 명령: pwsh -File .\scripts\setup-build-env.ps1 -InstallMissing" -ForegroundColor Yellow
    }
}

Write-Host "`n[다음 단계] 빌드 및 배포 산출물 생성:" -ForegroundColor Cyan
Write-Host "  pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Config Release -Arch all -Package" -ForegroundColor White
