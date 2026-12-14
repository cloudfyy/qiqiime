# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

# Unregister QiQi Wubi IME (TSF) for both x86 and x64 and verify removal
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\unregister_ime.ps1
#   powershell -ExecutionPolicy Bypass -File scripts\unregister_ime.ps1 -AutoElevate
#   powershell -ExecutionPolicy Bypass -File scripts\unregister_ime.ps1 -AutoElevate -RemoveUserData
param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [switch]$AutoElevate,
    [switch]$RemoveUserData,
    [Parameter(DontShow = $true)]
    [switch]$MachineRegistrationOnly
)

. (Join-Path $PSScriptRoot "common.ps1")
$dlls = Resolve-QiQiDllPaths -Config $Config

if (-not $dlls.X64 -and -not $dlls.X86) {
    Write-Error "No qiqiime.dll found to unregister."
}

$nativeDll = if ([Environment]::Is64BitOperatingSystem) { $dlls.X64 } else { $dlls.X86 }
$launcher = $null
if (-not $MachineRegistrationOnly -and $nativeDll) {
    $candidate = Join-Path (Split-Path -Parent $nativeDll) "QiQiIMEBrokerLauncher.exe"
    if (Test-Path -LiteralPath $candidate -PathType Leaf) { $launcher = $candidate }
}
$cleaner = $null
if ($RemoveUserData -and -not $MachineRegistrationOnly) {
    if (-not $nativeDll) {
        throw "Missing native DLL path for user data cleanup."
    }
    $cleaner = Join-Path (Split-Path -Parent $nativeDll) "QiQiIMESettings.exe"
    if (-not (Test-Path -LiteralPath $cleaner -PathType Leaf)) {
        throw "Missing native settings executable for user data cleanup: $cleaner"
    }
}

# Keep cleanup in the initiating account, even if UAC uses another administrator.
$unregisteredByElevation = Assert-QiQiAdminOrElevate -ScriptPath $PSCommandPath `
    -ForwardArgs @("-Config", $Config, "-MachineRegistrationOnly") `
    -AutoElevate:$AutoElevate -ReturnAfterElevation:($null -ne $launcher -or $null -ne $cleaner)

Write-QiQiStep "Unregistering TSF Text Service ($(Get-QiQiRuntimeArchitectures))"
if (-not $unregisteredByElevation) {
    if ($dlls.X86) {
        Invoke-QiQiRegsvr32 -DllPath $dlls.X86 -Is32Bit -Unregister
    }
    if ($dlls.X64 -and [Environment]::Is64BitOperatingSystem) {
        Invoke-QiQiRegsvr32 -DllPath $dlls.X64 -Unregister
    }
}

foreach ($arch in (Get-QiQiRuntimeArchitectures)) {
    if ($null -ne (Get-QiQiComDllPath -Architecture $arch)) {
        throw "$arch COM CLSID still exists after unregister"
    }
}
Write-QiQiPass "Registry cleanup verified"
if ($launcher) {
    foreach ($option in "--remove-logon", "--shutdown") {
        $control = Start-Process -FilePath $launcher -ArgumentList $option -Wait -PassThru -ErrorAction Stop
        try {
            if ($control.ExitCode -ne 0) {
                throw "Input method unregistered, but Launcher $option failed, exit code: $($control.ExitCode)."
            }
        } finally { $control.Dispose() }
    }
    Write-QiQiPass "Current user's Launcher logon entry and listener removed"
}
if ($cleaner) {
    Write-QiQiStep "Removing current user's default settings and dictionary data"
    $cleanup = Start-Process -FilePath $cleaner -ArgumentList "--remove-user-data" -Wait -PassThru
    if ($cleanup.ExitCode -ne 0) {
        throw "Input method unregistered, but user data cleanup failed, exit code: $($cleanup.ExitCode). Some data may remain."
    }
    Write-QiQiPass "Current user's default data removed; custom dictionaries and backups preserved"
}
Write-Host "`nUnregistered successfully." -ForegroundColor Green
