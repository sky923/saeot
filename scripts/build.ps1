<#
.SYNOPSIS
    새옷 (saeot) Windows 11 통합 빌드 및 배포 패키지 생성 스크립트 (x86 / x64 / ARM64)
.DESCRIPTION
    - Windows 11 이상 환경에서 x64, x86, arm64 타겟을 CMake + Ninja + MSVC(/MT 정적 링크)로 빌드합니다.
    - 실행 중인 DLL이 있어도 안전하게 핫스왑(HOT-SWAP) 패키징합니다.
    - -Package 지정 시 dist\releases\ 에 아키텍처별 배포 ZIP + SHA256SUMS.txt를 생성합니다.
.PARAMETER Config
    Release (기본값) 또는 Debug
.PARAMETER Arch
    all (기본값: 설치된 x64/x86/arm64 자동 빌드), 또는 쉼표 구분 아키텍처 (예: x64,x86 / arm64)
.PARAMETER Clean
    빌드 디렉터리 초기화 후 클린 빌드
.PARAMETER Package
    dist\releases\ 에 아키텍처별 배포 ZIP 및 SHA256SUMS.txt 생성
.PARAMETER StrictArch
    요청한 아키텍처의 MSVC 컴파일러가 미설치된 경우 경고 후 건너뛰지 않고 오류로 중단
.NOTES
    실행 권한: 일반 사용자 권한 (관리자 권한 불필요)
#>
param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [string]$Arch = "all",
    [string]$Version = "1.4.12",
    [switch]$Clean,
    [switch]$Package,
    [switch]$StrictArch
)

$ErrorActionPreference = "Stop"
$Root       = Split-Path -Parent $PSScriptRoot
$DistDir    = Join-Path $Root "dist"
$ReleaseDir = Join-Path $DistDir "releases"
$LangSrcDir = Join-Path $Root "lang"

# 1. Auto-initialize git submodules if third_party sources are missing (fresh git clone convenience!)
$ftCmake = Join-Path $Root "third_party\freetype\CMakeLists.txt"
$mhCmake = Join-Path $Root "third_party\minhook\CMakeLists.txt"
if (-not (Test-Path $ftCmake) -or -not (Test-Path $mhCmake)) {
    Write-Host "[SUBMODULE] third_party 소스를 초기화합니다 (git submodule update --init --recursive)..." -ForegroundColor Cyan
    Push-Location $Root
    try {
        git submodule update --init --recursive
    } finally {
        Pop-Location
    }
}

# 2. Locate Visual Studio VsDevCmd.bat dynamically (VS 2022 / VS 18 / BuildTools)
$VsDevCmd = $null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsInst = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    if ($vsInst) {
        $cand = Join-Path $vsInst "Common7\Tools\VsDevCmd.bat"
        if (Test-Path $cand) { $VsDevCmd = $cand }
    }
}
if (-not $VsDevCmd) {
    $VsDevCmd = (Get-ChildItem "C:\Program Files\Microsoft Visual Studio" -Recurse -Filter "VsDevCmd.bat" -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
}
if (-not $VsDevCmd) {
    $VsDevCmd = (Get-ChildItem "${env:ProgramFiles(x86)}\Microsoft Visual Studio" -Recurse -Filter "VsDevCmd.bat" -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
}
if (-not $VsDevCmd) {
    throw "Visual Studio VsDevCmd.bat를 찾을 수 없습니다. 먼저 scripts\setup-build-env.ps1 -InstallMissing 을 실행하세요."
}

$VsRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $VsDevCmd))
$MsvcLatest = Get-ChildItem (Join-Path $VsRoot "VC\Tools\MSVC") -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending | Select-Object -First 1

function Test-MsvcArchAvailable($TargetArch) {
    if (-not $MsvcLatest) { return $false }
    $sub = switch ($TargetArch) {
        "x64"   { "x64" }
        "x86"   { "x86" }
        "arm64" { "arm64" }
        default { $TargetArch }
    }
    foreach ($hostDir in @("Hostx64", "Hostarm64", "Hostx86")) {
        if (Test-Path (Join-Path $MsvcLatest.FullName "bin\$hostDir\$sub\cl.exe")) {
            return $true
        }
    }
    return $false
}

function Grant-HookDllAclSafe($DllPath) {
    if (-not (Test-Path $DllPath)) { return }
    # Preserve AppContainer (UWP/WinUI3) + LPAC (Chromium/Edge) Read+Execute ACL across hot-swap rebuilds!
    & icacls $DllPath /grant "*S-1-15-2-1:(RX)" /grant "*S-1-15-2-2:(RX)" /Q 2>$null | Out-Null
}

function Copy-ArtifactSafe($Src, $Dst) {
    $DstDir = Split-Path -Parent $Dst
    if (-not (Test-Path $DstDir)) { New-Item -ItemType Directory -Force -Path $DstDir | Out-Null }
    try {
        Copy-Item $Src $Dst -Force -ErrorAction Stop
    } catch {
        # Active injected DLL/EXE hot-swap on Windows: rename locked file out of the way, copy fresh binary!
        $Backup = "$Dst.old.$(Get-Random)"
        Move-Item $Dst $Backup -Force
        Copy-Item $Src $Dst -Force
        Write-Host "[HOT-SWAP] Active binary renamed to $(Split-Path -Leaf $Backup); fresh binary installed at $(Split-Path -Leaf $Dst)" -ForegroundColor Yellow
    }
    if ((Split-Path -Leaf $Dst) -like "saeot_hook*.dll") {
        Grant-HookDllAclSafe $Dst
    }
}

function Build-TargetArch($TargetArch) {
    $VsArch = switch ($TargetArch) {
        "x64"   { "amd64" }
        "x86"   { "x86" }
        "arm64" { "arm64" }
        default { throw "지원하지 않는 아키텍처: $TargetArch (사용 가능: x64, x86, arm64)" }
    }

    if (-not (Test-MsvcArchAvailable $TargetArch)) {
        $msg = "[$TargetArch] MSVC $TargetArch 컴파일러가 이 PC에 설치되어 있지 않습니다. (scripts\setup-build-env.ps1 -InstallMissing 으로 추가 가능)"
        if ($StrictArch) { throw $msg }
        Write-Host "[SKIP] $msg" -ForegroundColor Yellow
        return $false
    }

    $BuildDir = Join-Path $Root "build\$TargetArch-$Config"
    Write-Host "`n=== Building saeot (새옷) [$TargetArch / $Config] ===" -ForegroundColor Cyan
    if ($Clean -and (Test-Path $BuildDir)) { Remove-Item -Recurse -Force $BuildDir }

    $extraCmake = ""
    if ($TargetArch -eq "arm64") {
        $extraCmake = "-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=ARM64"
    }

    if (-not (Test-Path (Join-Path $BuildDir "build.ninja"))) {
        $cmd = "`"$VsDevCmd`" -arch=$VsArch -host_arch=amd64 -no_logo && cmake -S `"$Root`" -B `"$BuildDir`" -G Ninja $extraCmake -DCMAKE_BUILD_TYPE=$Config -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded && cmake --build `"$BuildDir`" --parallel"
    } else {
        $cmd = "`"$VsDevCmd`" -arch=$VsArch -host_arch=amd64 -no_logo && cmake --build `"$BuildDir`" --parallel"
    }
    cmd.exe /c $cmd
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed for $TargetArch (exit code $LASTEXITCODE)"
    }

    # Package per-arch folder dist\<arch>\
    $ArchDist = Join-Path $DistDir $TargetArch
    New-Item -ItemType Directory -Force -Path $ArchDist | Out-Null

    $HookDll = switch ($TargetArch) {
        "x64"   { "saeot_hook64.dll" }
        "x86"   { "saeot_hook32.dll" }
        "arm64" { "saeot_hookarm64.dll" }
    }
    $Files = @($HookDll, "saeot_svc.exe", "saeot_tray.exe", "saeot_cli.exe", "saeot_tests.exe")
    if ($TargetArch -eq "x86") { $Files += "saeot_helper32.exe" }

    foreach ($f in $Files) {
        $src = Join-Path $BuildDir $f
        if (Test-Path $src) {
            Copy-ArtifactSafe $src (Join-Path $ArchDist $f)
        }
    }
    if (Test-Path $LangSrcDir) {
        $archLang = Join-Path $ArchDist "lang"
        New-Item -ItemType Directory -Force -Path $archLang | Out-Null
        Copy-Item (Join-Path $LangSrcDir "*") $archLang -Recurse -Force
    }
    return $true
}

# Determine requested architectures
$RequestedArchs = if ($Arch -eq "all") {
    @("x64", "x86", "arm64")
} else {
    $Arch.Split(",") | ForEach-Object { $_.Trim().ToLower() } | Where-Object { $_ -ne "" }
}

New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

$BuiltArchs = @()
foreach ($a in $RequestedArchs) {
    if (Build-TargetArch $a) {
        $BuiltArchs += $a
    }
}

if ($BuiltArchs.Count -eq 0) {
    throw "빌드된 아키텍처가 없습니다. Visual Studio C++ 빌드 도구를 설치해 주세요."
}

# Populate top-level dist\ for immediate local execution on the host PC (x64 primary + x86 WoW64 helper)
$HostPrimary = if ($BuiltArchs -contains "x64") { "x64" } elseif ($BuiltArchs -contains "arm64") { "arm64" } else { "x86" }
$PrimaryDist = Join-Path $DistDir $HostPrimary
foreach ($item in Get-ChildItem $PrimaryDist -File) {
    Copy-ArtifactSafe $item.FullName (Join-Path $DistDir $item.Name)
}
if ($BuiltArchs -contains "x86") {
    foreach ($f in @("saeot_hook32.dll", "saeot_helper32.exe")) {
        $src = Join-Path $DistDir "x86\$f"
        if (Test-Path $src) { Copy-ArtifactSafe $src (Join-Path $DistDir $f) }
    }
}
if (Test-Path $LangSrcDir) {
    $topLang = Join-Path $DistDir "lang"
    New-Item -ItemType Directory -Force -Path $topLang | Out-Null
    Copy-Item (Join-Path $LangSrcDir "*") $topLang -Recurse -Force
}

# Optional Release ZIP Packaging + SHA256SUMS.txt
if ($Package) {
    New-Item -ItemType Directory -Force -Path $ReleaseDir | Out-Null
    $HashLines = @()

    foreach ($a in $BuiltArchs) {
        $stageDir = Join-Path $ReleaseDir "_stage_$a"
        if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
        New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

        Copy-Item (Join-Path $DistDir "$a\*") $stageDir -Recurse -Force
        # Include WoW64 32-bit companion inside x64 and arm64 packages when x86 was built!
        if (($a -eq "x64" -or $a -eq "arm64") -and ($BuiltArchs -contains "x86")) {
            foreach ($w in @("saeot_hook32.dll", "saeot_helper32.exe")) {
                $wp = Join-Path $DistDir "x86\$w"
                if (Test-Path $wp) { Copy-Item $wp (Join-Path $stageDir $w) -Force }
            }
        }
        # Include helper scripts & README inside each release ZIP
        $stageScripts = Join-Path $stageDir "scripts"
        New-Item -ItemType Directory -Force -Path $stageScripts | Out-Null
        foreach ($sc in @("install.ps1", "uninstall.ps1", "restore-native.ps1")) {
            $sp = Join-Path $Root "scripts\$sc"
            if (Test-Path $sp) { Copy-Item $sp (Join-Path $stageScripts $sc) -Force }
        }
        foreach ($docFile in @("README.md", "LICENSE", "THIRD_PARTY_LICENSES.txt")) {
            $dp = Join-Path $Root $docFile
            if (Test-Path $dp) { Copy-Item $dp (Join-Path $stageDir $docFile) -Force }
        }

        $zipName = "saeot-v$Version-win11-$a.zip"
        $zipPath = Join-Path $ReleaseDir $zipName
        if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
        Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath -CompressionLevel Optimal
        Remove-Item -Recurse -Force $stageDir

        $h = (Get-FileHash $zipPath -Algorithm SHA256).Hash.ToLower()
        $HashLines += "$h  $zipName"
        Write-Host "[PACKAGE] Created $zipName (SHA256: $($h.Substring(0,16))...)" -ForegroundColor Green
    }

    $sumsPath = Join-Path $ReleaseDir "SHA256SUMS.txt"
    $HashLines | Set-Content -Path $sumsPath -Encoding UTF8
    Write-Host "[PACKAGE] SHA256SUMS.txt written to $sumsPath" -ForegroundColor Green
}

Write-Host "`n[OK] saeot (새옷) 빌드 완료 [아키텍처: $($BuiltArchs -join ', ') | 구성: $Config]" -ForegroundColor Green
Write-Host "     실행 폴더: $DistDir" -ForegroundColor Cyan
Get-ChildItem $DistDir -File | Where-Object { $_.Name -notlike "*.old.*" } | Format-Table Name, Length, LastWriteTime -AutoSize
