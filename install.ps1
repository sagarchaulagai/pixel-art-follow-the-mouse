<#
.SYNOPSIS
    Lightweight per-user installer and uninstaller for Desktop Companion (no administrator privileges required).
.EXAMPLE
    .\install.ps1                  # Install portable build to %LOCALAPPDATA%\Programs\DesktopCompanion
    .\install.ps1 -SingleExe       # Install single-executable build
    .\install.ps1 -NoStartup       # Install without registering auto-start
    .\install.ps1 -Uninstall       # Cleanly remove Desktop Companion
#>
[CmdletBinding()]
param(
    [switch]$SingleExe,
    [switch]$NoStartup,
    [switch]$Launch,
    [switch]$Uninstall
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$InstallDir  = Join-Path $env:LOCALAPPDATA "Programs\DesktopCompanion"
$ExeTarget   = Join-Path $InstallDir "DesktopCompanion.exe"
$StartMenuLnk = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\Desktop Companion.lnk"
$RunKeyPath  = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
$UninstallKeyPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\DesktopCompanion"

function Stop-RunningCompanion {
    $procs = Get-Process -Name "DesktopCompanion", "DesktopCompanionSingle" -ErrorAction SilentlyContinue
    foreach ($p in $procs) {
        try {
            $p.CloseMainWindow() | Out-Null
            if (-not $p.WaitForExit(1500)) {
                Stop-Process -Id $p.Id -Force
            }
        } catch {}
    }
}

if ($Uninstall) {
    Write-Host "Uninstalling Desktop Companion..." -ForegroundColor Yellow
    Stop-RunningCompanion

    if (Test-Path $RunKeyPath) {
        Remove-ItemProperty -Path $RunKeyPath -Name "DesktopCompanion" -ErrorAction SilentlyContinue
    }
    if (Test-Path $UninstallKeyPath) {
        Remove-Item -Path $UninstallKeyPath -Recurse -Force -ErrorAction SilentlyContinue
    }
    if (Test-Path $StartMenuLnk) {
        Remove-Item -Path $StartMenuLnk -Force -ErrorAction SilentlyContinue
    }
    if (Test-Path $InstallDir) {
        Remove-Item -Path $InstallDir -Recurse -Force -ErrorAction SilentlyContinue
    }

    Write-Host "Desktop Companion has been uninstalled cleanly." -ForegroundColor Green
    Write-Host "Note: User settings remain in %LOCALAPPDATA%\DesktopCompanion\settings.json (delete manually if desired)."
    return
}

# Validate source distribution exists
$SourceDir = if ($SingleExe) {
    Join-Path $ProjectRoot "dist\DesktopCompanion-SingleExe"
} else {
    Join-Path $ProjectRoot "dist\DesktopCompanion"
}

if (-not (Test-Path (Join-Path $SourceDir "DesktopCompanion.exe"))) {
    throw "Distribution not found in $SourceDir. Run .\build.ps1 first."
}

Write-Host "Installing Desktop Companion to $InstallDir ..." -ForegroundColor Cyan
Stop-RunningCompanion

if (Test-Path $InstallDir) {
    Remove-Item -Path $InstallDir -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
Copy-Item -Path (Join-Path $SourceDir "*") -Destination $InstallDir -Recurse -Force

# Write self-contained uninstall helper inside install directory
$UninstallScript = Join-Path $InstallDir "uninstall.ps1"
@"
`$ErrorActionPreference = 'SilentlyContinue'
Get-Process -Name 'DesktopCompanion' | ForEach-Object { `$_.CloseMainWindow() | Out-Null; if (-not `$_.WaitForExit(1500)) { Stop-Process -Id `$_.Id -Force } }
Remove-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'DesktopCompanion'
Remove-Item -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\DesktopCompanion' -Recurse -Force
Remove-Item -Path '$StartMenuLnk' -Force
Start-Process powershell.exe -WindowStyle Hidden -ArgumentList "-NoProfile -Command `"Start-Sleep -Seconds 1; Remove-Item -Path '$InstallDir' -Recurse -Force`""
"@ | Set-Content -Path $UninstallScript -Encoding UTF8

# Create Start Menu shortcut
$wsh = New-Object -ComObject WScript.Shell
$sc = $wsh.CreateShortcut($StartMenuLnk)
$sc.TargetPath = $ExeTarget
$sc.WorkingDirectory = $InstallDir
$sc.IconLocation = "$ExeTarget,0"
$sc.Description = "Lightweight Native Windows Desktop Companion"
$sc.Save()

# Configure startup by default unless -NoStartup was passed
if (-not $NoStartup) {
    if (-not (Test-Path $RunKeyPath)) { New-Item -Path $RunKeyPath -Force | Out-Null }
    Set-ItemProperty -Path $RunKeyPath -Name "DesktopCompanion" -Value "`"$ExeTarget`""
} else {
    Remove-ItemProperty -Path $RunKeyPath -Name "DesktopCompanion" -ErrorAction SilentlyContinue
}

# Register per-user Apps & Features Uninstall entry
$estSizeKB = [int][math]::Ceiling(((Get-ChildItem $InstallDir -Recurse -File | Measure-Object Length -Sum).Sum) / 1KB)
New-Item -Path $UninstallKeyPath -Force | Out-Null
Set-ItemProperty -Path $UninstallKeyPath -Name "DisplayName"      -Value "Desktop Companion"
Set-ItemProperty -Path $UninstallKeyPath -Name "DisplayVersion"   -Value "1.0.0"
Set-ItemProperty -Path $UninstallKeyPath -Name "Publisher"        -Value "DesktopCompanion"
Set-ItemProperty -Path $UninstallKeyPath -Name "InstallLocation"  -Value $InstallDir
Set-ItemProperty -Path $UninstallKeyPath -Name "DisplayIcon"      -Value "$ExeTarget,0"
Set-ItemProperty -Path $UninstallKeyPath -Name "UninstallString"  -Value "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$UninstallScript`""
Set-ItemProperty -Path $UninstallKeyPath -Name "NoModify"         -Value 1 -Type DWord
Set-ItemProperty -Path $UninstallKeyPath -Name "NoRepair"         -Value 1 -Type DWord
Set-ItemProperty -Path $UninstallKeyPath -Name "EstimatedSize"    -Value $estSizeKB -Type DWord

Write-Host "Installation complete!" -ForegroundColor Green
Write-Host "  Executable : $ExeTarget"
Write-Host "  Start Menu : $StartMenuLnk"
Write-Host "  Auto-Start : $(if ($NoStartup) { 'Disabled' } else { 'Enabled (HKCU Run)' })"

if ($Launch) {
    Start-Process -FilePath $ExeTarget -WorkingDirectory $InstallDir
}
