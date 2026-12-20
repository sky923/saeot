<#
.SYNOPSIS
    새옷 (saeot) 완전 제거 및 Windows 순정 폰트 렌더링 복원 스크립트
.PARAMETER DeleteSettings
    사용자 설정 및 로그(saeot.ini, font_sub.ini, logs)도 질문 없이 즉시 삭제합니다.
.PARAMETER KeepSettings
    사용자 설정 파일(saeot.ini, font_sub.ini)은 보존하고 질문 없이 즉시 제거합니다.
.NOTES
    실행 권한: ★ 관리자 권한 PowerShell 권장 (관리자 자동 시작 작업까지 완전 삭제)
#>
param(
    [switch]$DeleteSettings,
    [switch]$KeepSettings
)

$ErrorActionPreference = "Continue"
$Root    = Split-Path -Parent $PSScriptRoot
$DistDir = if (Test-Path (Join-Path $Root "saeot_cli.exe")) { $Root } else { Join-Path $Root "dist" }
$Cli     = Join-Path $DistDir "saeot_cli.exe"

$IsAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)

Write-Host "=== 새옷 (saeot) 완전 제거 시작 ===" -ForegroundColor Cyan
if (-not $IsAdmin) {
    Write-Host "[권한 안내] 일반 권한으로 실행 중입니다. 관리자 권한으로 설치했던 경우 관리자 PowerShell에서 실행하는 것을 권장합니다." -ForegroundColor Yellow
}

if (Test-Path $Cli) {
    $cliArgs = @("uninstall")
    if ($DeleteSettings) { $cliArgs += "--delete-settings" }
    elseif ($KeepSettings) { $cliArgs += "--keep-settings" }
    & $Cli @cliArgs
} else {
    # saeot_cli.exe가 없는 경우 독립 복구 스크립트로 순정 상태 복원
    & (Join-Path $PSScriptRoot "restore-native.ps1")
}

Write-Host "`n[완료] 새옷 (saeot) 제거 및 Windows 순정 상태 복구가 완료되었습니다." -ForegroundColor Green
