<#
.SYNOPSIS
    새옷 (saeot) Windows 11 통합 빌드 및 배포 패키지 생성 스크립트 (x86 / x64 / ARM64)
.DESCRIPTION
    - Windows 11 이상 환경에서 x64, x86, arm64 타겟을 CMake + Ninja + MSVC(/MT 정적 링크)로 빌드합니다.
    - 실행 중인 DLL이 있어도 안전하게 핫스왑(HOT-SWAP) 패키징합니다.
    - -Package 지정 시 dist\releases\ 에 아키텍처별 관리자 설치 패키지(*-setup.exe) + ZIP + SHA256SUMS.txt를 생성합니다.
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
    [string]$Version = "",
    [ValidateSet("auto", "release", "beta")]
    [string]$Channel = "auto",
    [switch]$Clean,
    [switch]$Package,
    [switch]$StrictArch
)

$ErrorActionPreference = "Stop"
$Root       = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Version)) {
    $verFile = Join-Path $Root "VERSION"
    if (-not (Test-Path $verFile)) {
        throw "루트 VERSION 파일을 찾을 수 없습니다: $verFile"
    }
    $Version = (Get-Content -Path $verFile -Raw).Trim()
}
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
$MsBuildExe = Join-Path $VsRoot "MSBuild\Current\Bin\amd64\MSBuild.exe"
if (-not (Test-Path $MsBuildExe)) { $MsBuildExe = Join-Path $VsRoot "MSBuild\Current\Bin\MSBuild.exe" }
$WinUiProj  = Join-Path $Root "src\ui\SaeotWinUI.vcxproj"

# Detect matching MSVC PlatformToolset (v145 for VS 2026 / v143 for VS 2022) & latest Windows 11 SDK
$DetectedToolset = "v143"
if (Test-Path (Join-Path $VsRoot "MSBuild\Microsoft\VC\v180\Platforms\x64\PlatformToolsets\v145")) {
    $DetectedToolset = "v145"
} elseif (Test-Path (Join-Path $VsRoot "MSBuild\Microsoft\VC\v170\Platforms\x64\PlatformToolsets\v143")) {
    $DetectedToolset = "v143"
}
$WinSdkLatest = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\Include" -Directory -ErrorAction SilentlyContinue |
    Where-Object {
        $_.Name -match '^10\.0\.\d+\.\d+$' -and
        (Test-Path (Join-Path $_.FullName "um\windows.h")) -and
        (Test-Path (Join-Path $_.FullName "cppwinrt\winrt\base.h"))
    } | Sort-Object Name -Descending | Select-Object -First 1
$WinSdkVer = if ($WinSdkLatest) { $WinSdkLatest.Name } else { "10.0.26100.0" }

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
    # Best-effort: never abort non-elevated developer builds if icacls cannot update ACLs on an existing file.
    cmd.exe /c "icacls `"$DllPath`" /grant *S-1-15-2-1:(RX) /grant *S-1-15-2-2:(RX) /Q >nul 2>&1"
    $global:LASTEXITCODE = 0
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

    $EffectiveChannel = if ($Channel -eq "auto") {
        if ($Version -like "*-*") { "beta" } else { "release" }
    } else {
        $Channel.ToLower()
    }
    $extraCmake = "-DSAEOT_FULL_VERSION=`"$Version`" -DSAEOT_BUILD_CHANNEL=`"$EffectiveChannel`""
    if ($TargetArch -eq "arm64") {
        $extraCmake = "-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=ARM64 $extraCmake"
    }

    $stampPath = Join-Path $BuildDir ".saeot_ver_stamp"
    $stampVal  = "$Version|$EffectiveChannel"
    $needConfig = (-not (Test-Path (Join-Path $BuildDir "build.ninja"))) -or
                  (-not (Test-Path $stampPath)) -or
                  ((Get-Content $stampPath -Raw -ErrorAction SilentlyContinue).Trim() -ne $stampVal)

    if ($needConfig) {
        $cmd = "`"$VsDevCmd`" -arch=$VsArch -host_arch=amd64 -no_logo && cmake -S `"$Root`" -B `"$BuildDir`" -G Ninja $extraCmake -DCMAKE_BUILD_TYPE=$Config -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded && cmake --build `"$BuildDir`" --parallel"
    } else {
        $cmd = "`"$VsDevCmd`" -arch=$VsArch -host_arch=amd64 -no_logo && cmake --build `"$BuildDir`" --parallel"
    }
    cmd.exe /c $cmd
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed for $TargetArch (exit code $LASTEXITCODE)"
    }
    Set-Content -Path $stampPath -Value $stampVal -NoNewline

    # Package per-arch folder dist\<arch>\
    $ArchDist = Join-Path $DistDir $TargetArch
    New-Item -ItemType Directory -Force -Path $ArchDist | Out-Null

    $HookDll = switch ($TargetArch) {
        "x64"   { "saeot_hook64.dll" }
        "x86"   { "saeot_hook32.dll" }
        "arm64" { "saeot_hookarm64.dll" }
    }
    $Files = @($HookDll, "saeot_svc.exe", "saeot_cli.exe", "saeot_tests.exe")
    if ($TargetArch -eq "x86") { $Files += "saeot_helper32.exe" }

    foreach ($f in $Files) {
        $src = Join-Path $BuildDir $f
        if (Test-Path $src) {
            Copy-ArtifactSafe $src (Join-Path $ArchDist $f)
        }
    }

    # Build WinUI 3 C++/WinRT Self-Contained UI (saeot_tray.exe + Windows App Runtime)
    if ((Test-Path $WinUiProj) -and (Test-Path $MsBuildExe)) {
        $MsbPlat = switch ($TargetArch) {
            "x64"   { "x64" }
            "x86"   { "Win32" }
            "arm64" { "ARM64" }
        }
        $isBetaNum = if ($EffectiveChannel -eq "beta") { "1" } else { "0" }
        Write-Host "--- Building WinUI 3 C++/WinRT UI [$TargetArch / $Config / $DetectedToolset / SDK $WinSdkVer] ---" -ForegroundColor Cyan
        & $MsBuildExe $WinUiProj /restore /t:Build `
            "/p:Configuration=$Config" `
            "/p:Platform=$MsbPlat" `
            "/p:PlatformToolset=$DetectedToolset" `
            "/p:WindowsTargetPlatformVersion=$WinSdkVer" `
            "/p:SaeotFullVersion=$Version" `
            "/p:SaeotBuildChannel=$EffectiveChannel" `
            "/p:SaeotIsBetaBuild=$isBetaNum" `
            /m /v:minimal
        if ($LASTEXITCODE -ne 0) {
            throw "WinUI 3 build failed for $TargetArch (exit code $LASTEXITCODE)"
        }

        $WinUiOut = Join-Path $Root "build\winui\$TargetArch-$Config"
        $SkipExts = @(".pdb", ".lib", ".exp", ".winmd", ".xml", ".ilk", ".iobj", ".ipdb", ".recipe", ".lastbuildstate")
        foreach ($wf in (Get-ChildItem $WinUiOut -Recurse -File)) {
            if ($SkipExts -contains $wf.Extension.ToLower()) { continue }
            $rel = $wf.FullName.Substring($WinUiOut.Length).TrimStart('\', '/')
            Copy-ArtifactSafe $wf.FullName (Join-Path $ArchDist $rel)
        }
        # Mirror saeot_tray.exe into CMake build dir too so running build\<arch>\saeot_tests.exe finds it
        $winUiExe = Join-Path $WinUiOut "saeot_tray.exe"
        if (Test-Path $winUiExe) {
            Copy-ArtifactSafe $winUiExe (Join-Path $BuildDir "saeot_tray.exe")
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
foreach ($item in (Get-ChildItem $PrimaryDist -Recurse -File)) {
    $rel = $item.FullName.Substring($PrimaryDist.Length).TrimStart('\', '/')
    Copy-ArtifactSafe $item.FullName (Join-Path $DistDir $rel)
}
foreach ($f in @("saeot_hook32.dll", "saeot_helper32.exe")) {
    $src = Join-Path $DistDir "x86\$f"
    if (Test-Path $src) { Copy-ArtifactSafe $src (Join-Path $DistDir $f) }
}
if (Test-Path $LangSrcDir) {
    $topLang = Join-Path $DistDir "lang"
    New-Item -ItemType Directory -Force -Path $topLang | Out-Null
    Copy-Item (Join-Path $LangSrcDir "*") $topLang -Recurse -Force
}

# Optional Release Packaging: Self-Extracting Admin Setup (*-setup.exe) + ZIP + SHA256SUMS.txt
if ($Package) {
    Add-Type -TypeDefinition @"
using System;
using System.IO;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public static class SaeotSetupPacker {
    private const uint COMPRESS_ALGORITHM_LZMS = 5;
    private static readonly IntPtr RT_RCDATA = (IntPtr)10;

    [DllImport("cabinet.dll", SetLastError = true)]
    private static extern bool CreateCompressor(uint alg, IntPtr alloc, out IntPtr handle);

    [DllImport("cabinet.dll", SetLastError = true)]
    private static extern bool Compress(IntPtr handle, byte[] src, UIntPtr srcLen, byte[] dst, UIntPtr dstLen, out UIntPtr outLen);

    [DllImport("cabinet.dll", SetLastError = true)]
    private static extern bool CloseCompressor(IntPtr handle);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr BeginUpdateResourceW(string pFileName, bool bDeleteExistingResources);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool UpdateResourceW(IntPtr hUpdate, IntPtr lpType, IntPtr lpName, ushort wLanguage, byte[] lpData, uint cb);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool EndUpdateResourceW(IntPtr hUpdate, bool fDiscard);

    public static int PackIntoSetup(string stageDir, string setupExePath) {
        string[] allFiles = Directory.GetFiles(stageDir, "*", SearchOption.AllDirectories);
        Array.Sort(allFiles, StringComparer.OrdinalIgnoreCase);

        byte[] archive;
        using (var ms = new MemoryStream())
        using (var bw = new BinaryWriter(ms, Encoding.UTF8, true)) {
            bw.Write(Encoding.ASCII.GetBytes("SAEO"));
            bw.Write((uint)1);
            bw.Write((uint)allFiles.Length);
            foreach (string fullPath in allFiles) {
                string rel = fullPath.Substring(stageDir.Length).TrimStart('\\', '/');
                byte[] relBytes = Encoding.UTF8.GetBytes(rel);
                byte[] fileBytes = File.ReadAllBytes(fullPath);
                bw.Write((uint)relBytes.Length);
                bw.Write(relBytes);
                bw.Write((ulong)fileBytes.Length);
                bw.Write(fileBytes);
            }
            bw.Flush();
            archive = ms.ToArray();
        }

        IntPtr hComp;
        if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, IntPtr.Zero, out hComp)) {
            throw new InvalidOperationException("CreateCompressor(LZMS) failed: " + Marshal.GetLastWin32Error());
        }
        byte[] compressed;
        try {
            UIntPtr needed;
            Compress(hComp, archive, (UIntPtr)archive.Length, null, UIntPtr.Zero, out needed);
            compressed = new byte[(int)needed.ToUInt64()];
            UIntPtr written;
            if (!Compress(hComp, archive, (UIntPtr)archive.Length, compressed, needed, out written)) {
                throw new InvalidOperationException("Compress(LZMS) failed: " + Marshal.GetLastWin32Error());
            }
            if ((int)written.ToUInt64() != compressed.Length) {
                Array.Resize(ref compressed, (int)written.ToUInt64());
            }
        } finally {
            CloseCompressor(hComp);
        }

        byte[] payload;
        using (var pms = new MemoryStream(12 + compressed.Length))
        using (var pbw = new BinaryWriter(pms)) {
            pbw.Write(Encoding.ASCII.GetBytes("SAEZ"));
            pbw.Write((ulong)archive.Length);
            pbw.Write(compressed);
            pbw.Flush();
            payload = pms.ToArray();
        }

        IntPtr hUpd = BeginUpdateResourceW(setupExePath, false);
        if (hUpd == IntPtr.Zero) {
            throw new InvalidOperationException("BeginUpdateResourceW failed: " + Marshal.GetLastWin32Error());
        }
        bool ok = UpdateResourceW(hUpd, RT_RCDATA, (IntPtr)101, 0, payload, (uint)payload.Length);
        if (!EndUpdateResourceW(hUpd, !ok) || !ok) {
            throw new InvalidOperationException("UpdateResourceW/EndUpdateResourceW failed: " + Marshal.GetLastWin32Error());
        }
        return allFiles.Length;
    }
}
"@ -ErrorAction Stop

    New-Item -ItemType Directory -Force -Path $ReleaseDir | Out-Null
    $HashLines = @()

    foreach ($a in $BuiltArchs) {
        $stageDir = Join-Path $ReleaseDir "_stage_$a"
        if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
        New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

        Copy-Item (Join-Path $DistDir "$a\*") $stageDir -Recurse -Force
        # Remove test harness from packaged end-user payload
        $stagedTests = Join-Path $stageDir "saeot_tests.exe"
        if (Test-Path $stagedTests) { Remove-Item -Force $stagedTests }

        # Include WoW64 32-bit companion inside x64 and arm64 packages whenever built artifacts exist in dist\x86
        if ($a -eq "x64" -or $a -eq "arm64") {
            foreach ($w in @("saeot_hook32.dll", "saeot_helper32.exe")) {
                $wp = Join-Path $DistDir "x86\$w"
                if (Test-Path $wp) {
                    Copy-Item $wp (Join-Path $stageDir $w) -Force
                } else {
                    Write-Warning "WoW64 32-bit companion not found at $wp — run with -Arch x86 first (or -Arch all) to bundle 32-bit app support."
                }
            }
        }
        foreach ($docFile in @("README.md", "LICENSE", "THIRD_PARTY_LICENSES.txt")) {
            $dp = Join-Path $Root $docFile
            if (Test-Path $dp) { Copy-Item $dp (Join-Path $stageDir $docFile) -Force }
        }

        # 1. Build self-extracting Administrator System Installer (*-setup.exe)
        $setupStub = Join-Path $Root "build\$a-$Config\saeot_setup.exe"
        if (Test-Path $setupStub) {
            $setupName = "saeot-v$Version-win11-$a-setup.exe"
            $setupPath = Join-Path $ReleaseDir $setupName
            if (Test-Path $setupPath) { Remove-Item -Force $setupPath }
            Copy-Item $setupStub $setupPath -Force
            $packedCount = [SaeotSetupPacker]::PackIntoSetup($stageDir, $setupPath)
            $hs = (Get-FileHash $setupPath -Algorithm SHA256).Hash.ToLower()
            $HashLines += "$hs  $setupName"
            $mb = [Math]::Round((Get-Item $setupPath).Length / 1MB, 2)
            Write-Host "[PACKAGE] Created $setupName ($mb MB, $packedCount files, SHA256: $($hs.Substring(0,16))...)" -ForegroundColor Green
        }

        # 2. Build companion portable ZIP archive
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
