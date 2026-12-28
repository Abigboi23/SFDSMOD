param(
    [ValidateSet("install", "uninstall", "status")]
    [string]$Action = "status",
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$SdkRoot = Join-Path $RepoRoot "mods\sdk"
$BuiltDll = Join-Path $SdkRoot "build\dinput8.dll"
$DefaultIni = Join-Path $SdkRoot "dsr_sdk.ini"

$TargetDll = Join-Path $GameDir "dinput8.dll"
$TargetIni = Join-Path $GameDir "dsr_sdk.ini"
$TargetLog = Join-Path $GameDir "dsr_sdk.log"

switch ($Action) {
    "status" {
        Write-Host "GameDir: $GameDir"
        Write-Host "  dinput8.dll deployed : $(Test-Path $TargetDll)"
        Write-Host "  dsr_sdk.ini deployed : $(Test-Path $TargetIni)"
        Write-Host "  dsr_sdk.log present  : $(Test-Path $TargetLog)"
    }
    "install" {
        if (-not (Test-Path $BuiltDll)) {
            throw "Built dinput8.dll not found at $BuiltDll. Build mods/sdk first."
        }
        if (-not (Test-Path $GameDir)) {
            throw "Game directory not found: $GameDir"
        }
        Copy-Item -Force $BuiltDll $TargetDll
        if (-not (Test-Path $TargetIni)) {
            Copy-Item -Force $DefaultIni $TargetIni
        }
        Write-Host "Installed dinput8.dll to $TargetDll"
        Write-Host "IMPORTANT: Always launch DARK SOULS: REMASTERED offline while mods/hooks are active."
    }
    "uninstall" {
        foreach ($f in @($TargetDll, $TargetIni, $TargetLog)) {
            if (Test-Path $f) {
                Remove-Item -Force $f
                Write-Host "Removed $f"
            }
        }
        Write-Host "Uninstall complete."
    }
}
