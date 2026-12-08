<#
.SYNOPSIS
    새옷 (saeot) 완전 제거 및 Windows 11 순정 폰트 렌더링 복원 스크립트
.NOTES
    실행 권한: ★ 관리자 권한 PowerShell 권장 (관리자 자동 시작 작업까지 완전 삭제)
#>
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
    & $Cli uninstall
}

# 최후 안전 복구 스크립트도 함께 실행하여 잔여 흔적 0% 보장
& (Join-Path $PSScriptRoot "restore-native.ps1")
Write-Host "`n[완료] 새옷 (saeot) 제거 및 Windows 11 순정 상태 복구가 완료되었습니다." -ForegroundColor Green
