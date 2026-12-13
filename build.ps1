<#
.SYNOPSIS
    Automated end-to-end build, asset optimization, packaging, and validation script for DesktopCompanion.
.DESCRIPTION
    1. Detects Visual Studio Build Tools, MSVC, CMake, Ninja, and Python + Pillow.
    2. Validates original sprite sheets and manifests (non-destructive).
    3. Optimizes sprite atlases, unified animations.json, and app.ico.
    4. Compiles Release x64 Portable and Single-Executable targets.
    5. Packages dist/DesktopCompanion and dist/DesktopCompanion-SingleExe.
    6. Validates PE headers, GUI subsystem, and executes a clean runtime smoke test.
#>
[CmdletBinding()]
param(
    [switch]$SkipOptimize,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ProjectRoot

function Write-Step([string]$Msg) {
    Write-Host "`n==> $Msg" -ForegroundColor Cyan
}

# 1. Detect development environment
Write-Step "1/6 Detecting development environment"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found. Install Visual Studio Build Tools with Desktop development with C++."
}

$vsInfoJson = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json
$vsInfo = $vsInfoJson | ConvertFrom-Json
if (-not $vsInfo -or $vsInfo.Count -eq 0) {
    throw "Visual Studio C++ x64 Build Tools not found. Install the 'Desktop development with C++' workload."
}
$vsPath = $vsInfo[0].installationPath
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    throw "vcvars64.bat not found at: $vcvars"
}
Write-Host "  Visual Studio : $($vsInfo[0].displayName) ($($vsInfo[0].installationVersion))"
Write-Host "  vcvars64.bat  : $vcvars"

$pythonCmd = Get-Command python -ErrorAction SilentlyContinue
if (-not $pythonCmd) {
    throw "Python not found in PATH. Install Python 3.10+ and Pillow (pip install pillow)."
}
$pyVer = & python --version 2>&1
$pilVer = & python -c "import PIL; print(PIL.__version__)" 2>&1
if ($LASTEXITCODE -ne 0) {
    throw "Python Pillow is required for asset validation/optimization. Run: pip install pillow"
}
Write-Host "  Python        : $pyVer (Pillow $pilVer)"

# 2. Validate original assets
Write-Step "2/6 Validating original sprite assets"
& python (Join-Path $ProjectRoot "tools\optimize_assets.py") --root $ProjectRoot --validate-only
if ($LASTEXITCODE -ne 0) {
    throw "Asset validation failed."
}

# 3. Optimize assets
if (-not $SkipOptimize) {
    Write-Step "3/6 Optimizing sprite atlases and generating app icon"
    & python (Join-Path $ProjectRoot "tools\optimize_assets.py") --root $ProjectRoot
    if ($LASTEXITCODE -ne 0) {
        throw "Asset optimization failed."
    }
} else {
    Write-Step "3/6 Skipping asset optimization (-SkipOptimize specified)"
}

# 4. Release x64 compilation
Write-Step "4/6 Compiling Release x64 executables (Portable + Single-Exe)"
$buildDir = Join-Path $ProjectRoot "build"
if ($Clean -and (Test-Path $buildDir)) {
    Remove-Item -Recurse -Force $buildDir
}

$cmdLine = "`"$vcvars`" >nul && cmake -S `"$ProjectRoot`" -B `"$buildDir`" -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build `"$buildDir`" --config Release"
& cmd.exe /c $cmdLine
if ($LASTEXITCODE -ne 0) {
    throw "CMake / MSVC Release build failed."
}

$portableExeSrc = Join-Path $buildDir "DesktopCompanion.exe"
$singleExeSrc   = Join-Path $buildDir "DesktopCompanionSingle.exe"
if (-not (Test-Path $portableExeSrc) -or -not (Test-Path $singleExeSrc)) {
    throw "Expected compiled executables were not found in $buildDir"
}

# 5. Package distributions
Write-Step "5/6 Packaging distributions"
# Gracefully close any running DesktopCompanion instance so dist/ can be updated cleanly
$runningCompanions = Get-Process -Name "DesktopCompanion", "DesktopCompanionSingle" -ErrorAction SilentlyContinue
if ($runningCompanions) {
    Write-Host "  Stopping running DesktopCompanion instance before packaging..."
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class StopHelper {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
}
"@ -ErrorAction SilentlyContinue
    $ctrlHwnd = [StopHelper]::FindWindow("DesktopCompanion_ControllerWnd_v1", $null)
    if ($ctrlHwnd -ne [IntPtr]::Zero) {
        [StopHelper]::PostMessage($ctrlHwnd, 0x0111, [IntPtr]40017, [IntPtr]::Zero) | Out-Null # IDM_EXIT
    }
    foreach ($p in $runningCompanions) {
        if (-not $p.WaitForExit(1500)) {
            Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
        }
    }
    Start-Sleep -Milliseconds 200
}

$distRoot     = Join-Path $ProjectRoot "dist"
$portableDist = Join-Path $distRoot "DesktopCompanion"
$singleDist   = Join-Path $distRoot "DesktopCompanion-SingleExe"

foreach ($d in @($portableDist, $singleDist)) {
    if (Test-Path $d) { Remove-Item -Recurse -Force $d }
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}

# Portable package
$portableAssets = Join-Path $portableDist "assets"
New-Item -ItemType Directory -Force -Path $portableAssets | Out-Null
Copy-Item $portableExeSrc (Join-Path $portableDist "DesktopCompanion.exe")
Copy-Item (Join-Path $ProjectRoot "assets_optimized\animations.json") $portableAssets
Copy-Item (Join-Path $ProjectRoot "assets_optimized\*_atlas.png") $portableAssets
Copy-Item (Join-Path $ProjectRoot "README.md") (Join-Path $portableDist "README.md")

# Single-Exe package
Copy-Item $singleExeSrc (Join-Path $singleDist "DesktopCompanion.exe")
Copy-Item (Join-Path $ProjectRoot "README.md") (Join-Path $singleDist "README.md")

$portableTotal = (Get-ChildItem $portableDist -Recurse -File | Measure-Object Length -Sum).Sum
$singleTotal   = (Get-Item (Join-Path $singleDist "DesktopCompanion.exe")).Length
Write-Host ("  Portable package   : {0} ({1:N1} KB exe, {2:N2} MB total)" -f $portableDist, ((Get-Item (Join-Path $portableDist "DesktopCompanion.exe")).Length / 1KB), ($portableTotal / 1MB))
Write-Host ("  Single-Exe package : {0} ({1:N2} MB self-contained exe)" -f $singleDist, ($singleTotal / 1MB))

# 6. Basic validation of generated executables
Write-Step "6/6 Validating compiled executables"
foreach ($exe in @((Join-Path $portableDist "DesktopCompanion.exe"), (Join-Path $singleDist "DesktopCompanion.exe"))) {
    $hdrOut = & cmd.exe /c "`"$vcvars`" >nul && dumpbin /headers `"$exe`""
    if (-not ($hdrOut -match "8664 machine \(x64\)")) {
        throw "Validation failed: $exe is not x64."
    }
    if (-not ($hdrOut -match "2 subsystem \(Windows GUI\)")) {
        throw "Validation failed: $exe is not Windows GUI subsystem."
    }
    $vi = (Get-Item $exe).VersionInfo
    Write-Host ("  [OK] {0} | x64 GUI | v{1} | {2:N1} KB" -f (Split-Path $exe -Leaf), $vi.FileVersion, ((Get-Item $exe).Length / 1KB))
}

# Quick non-intrusive diagnostic smoke test on both Portable and Single-Exe builds
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class Win32Helper {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindow(string lpClassName, string lpWindowName);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
}
"@ -ErrorAction SilentlyContinue

function Invoke-SmokeTest([string]$ExePath, [string]$Label) {
    $diagFile = Join-Path $env:TEMP ("dc_smoke_" + $Label + ".json")
    if (Test-Path $diagFile) { Remove-Item -Force $diagFile }
    $proc = Start-Process -FilePath $ExePath -WorkingDirectory (Split-Path $ExePath -Parent) -ArgumentList "--hidden", "--no-startup-reg", "--diag-dump", "`"$diagFile`"" -PassThru
    $deadline = (Get-Date).AddSeconds(3)
    while (-not (Test-Path $diagFile) -and (Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 50
    }
    $hwnd = [Win32Helper]::FindWindow("DesktopCompanion_ControllerWnd_v1", $null)
    if ($hwnd -ne [IntPtr]::Zero) {
        [Win32Helper]::PostMessage($hwnd, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null # WM_CLOSE
    }
    if (-not $proc.WaitForExit(2000)) {
        Stop-Process -Id $proc.Id -Force
    }
    if (Test-Path $diagFile) {
        $diag = Get-Content $diagFile -Raw | ConvertFrom-Json
        Write-Host ("  [OK] Smoke test ({0}): source={1}, animations={2}, monitors={3}, cachedBytes={4}, exitCode={5}" -f $Label, $diag.assetSource, $diag.animationCount, $diag.monitorCount, $diag.cachedBytes, $proc.ExitCode)
        Remove-Item -Force $diagFile -ErrorAction SilentlyContinue
    } else {
        throw "Smoke test ($Label) did not write diagnostic file."
    }
}

Invoke-SmokeTest (Join-Path $portableDist "DesktopCompanion.exe") "portable"
Invoke-SmokeTest (Join-Path $singleDist "DesktopCompanion.exe") "single_exe"

Write-Host "`nBuild and packaging completed successfully." -ForegroundColor Green
