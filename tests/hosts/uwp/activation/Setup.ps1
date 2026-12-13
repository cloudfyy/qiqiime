# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding(SupportsShouldProcess, ConfirmImpact = 'High')]
param(
    [Parameter(Mandatory)]
    [ValidateSet('Register', 'Stop', 'Unregister')]
    [string] $Action
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitProcess) { throw 'Run this fixture from 64-bit PowerShell.' }

# Dedicated test IDs, also used by activation/probe.h.
$clsid = '{8A0F12AA-2878-41D4-BED2-23C0BE0711B6}'
$appId = '{7BD7D02D-BC49-4E63-A564-7A71C0F2B179}'
$name = 'QiQi UWP Activation Test'
$classKey = "HKLM:\SOFTWARE\Classes\CLSID\$clsid"
$appKey = "HKLM:\SOFTWARE\Classes\AppID\$appId"
$localServerKey = Join-Path $classKey 'LocalServer32'
$directory = Join-Path $env:ProgramFiles $name
$executable = 'QiQiUwpActivationServer.exe'
$server = Join-Path $directory $executable

function Get-TestServers {
    param([switch] $AllSessions)

    $sessionId = [Diagnostics.Process]::GetCurrentProcess().SessionId
    foreach ($process in (Get-CimInstance Win32_Process -Filter "Name='$executable'" |
            Where-Object { $AllSessions -or $_.SessionId -eq $sessionId })) {
        if (!$process.ExecutablePath) { throw "Cannot verify the path of test server PID $($process.ProcessId)." }
        if ($process.ExecutablePath -eq $server) { $process }
    }
}

function Read-RegistryValue([string] $Path, [string] $Value) {
    $key = Get-Item -LiteralPath $Path
    try { $key.GetValue($Value) } finally { $key.Dispose() }
}

if ($Action -eq 'Stop') {
    $processes = @(Get-TestServers)
    foreach ($process in $processes) {
        if ($PSCmdlet.ShouldProcess("PID $($process.ProcessId)", 'Stop the isolated COM test server')) {
            $running = Get-Process -Id $process.ProcessId
            Stop-Process -Id $process.ProcessId -Confirm:$false
            if (!$running.WaitForExit(5000)) { throw "Test server PID $($process.ProcessId) did not exit." }
        }
    }
    if (!$processes.Count) { Write-Host 'No isolated test server is running in this session.' }
    return
}

if (!$WhatIfPreference -and
    ![Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "$Action requires an elevated PowerShell; use -WhatIf to preview."
}

if ($Action -eq 'Unregister') {
    if (!(Test-Path -LiteralPath $classKey) -and !(Test-Path -LiteralPath $appKey) -and
        !(Test-Path -LiteralPath $directory)) { return }
    if ((Read-RegistryValue $classKey 'AppID') -ne $appId -or
        (Read-RegistryValue $appKey '') -ne $name -or
        (Read-RegistryValue $localServerKey 'ServerExecutable') -ne $server) {
        throw 'Refusing to remove a registration not owned by this fixture.'
    }
    $stage = Get-Item -LiteralPath $directory
    if (!$stage.PSIsContainer -or ($stage.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        @(Get-ChildItem -LiteralPath $directory -Force | Where-Object Name -ne $executable).Count) {
        throw 'The test directory does not match the installed fixture.'
    }
    if (@(Get-TestServers -AllSessions).Count) {
        throw 'Stop the isolated test server in its own Windows session before unregistering.'
    }
    if ($PSCmdlet.ShouldProcess($name, 'Remove only the test CLSID, AppID and executable')) {
        Remove-Item -LiteralPath $classKey, $appKey -Recurse
        Remove-Item -LiteralPath $server, $directory
    }
    return
}

foreach ($path in $classKey, $appKey, $directory,
        "HKCU:\SOFTWARE\Classes\CLSID\$clsid", "HKCU:\SOFTWARE\Classes\AppID\$appId") {
    if (Test-Path -LiteralPath $path) { throw "Refusing to overwrite existing test target: $path" }
}
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..\..'))
$source = Join-Path $repo "build\hosts\uwp\Release\$executable"
if (!(Test-Path -LiteralPath $source -PathType Leaf)) {
    throw 'Build the Release fixture with Package.ps1 -Profile activation first.'
}
$packages = @(Get-AppxPackage -Name 'Cloudfyy.QiQiUwp.activation')
if ($packages.Count -ne 1) { throw 'Install the activation test package for this Windows account first.' }
if (!$PSCmdlet.ShouldProcess($name, 'Install a dedicated local COM class for the activation test package')) { return }

if (!('QiQiActivationTestSid' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Security.Principal;
public static class QiQiActivationTestSid {
    [DllImport("userenv.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int DeriveAppContainerSidFromAppContainerName(string name, out IntPtr sid);
    [DllImport("advapi32.dll")] private static extern IntPtr FreeSid(IntPtr sid);
    public static SecurityIdentifier Derive(string name) {
        IntPtr sid;
        Marshal.ThrowExceptionForHR(DeriveAppContainerSidFromAppContainerName(name, out sid));
        try { return new SecurityIdentifier(sid); }
        finally { FreeSid(sid); }
    }
}
'@
}
$sid = [QiQiActivationTestSid]::Derive($packages[0].PackageFamilyName)

function Grant-TestFileRead([string] $Path) {
    $acl = Get-Acl -LiteralPath $Path
    $rule = [Security.AccessControl.FileSystemAccessRule]::new($sid, 'ReadAndExecute', 'Allow')
    $acl.SetAccessRule($rule)
    Set-Acl -LiteralPath $Path -AclObject $acl
}

$created = [Collections.Generic.List[string]]::new()
try {
    New-Item -Path $directory -ItemType Directory | Out-Null
    $created.Add($directory)
    Grant-TestFileRead $directory
    Copy-Item -LiteralPath $source -Destination $server
    Grant-TestFileRead $server

    New-Item -Path $appKey -Value $name | Out-Null
    $created.Add($appKey)
    New-ItemProperty -LiteralPath $appKey -Name RunAs -Value 'Interactive User' | Out-Null
    New-ItemProperty -LiteralPath $appKey -Name AuthenticationLevel -PropertyType DWord -Value 6 | Out-Null
    foreach ($permission in @{ AccessPermission = '3'; LaunchPermission = 'B' }.GetEnumerator()) {
        $mask = '0x' + $permission.Value
        $descriptor = [Security.AccessControl.RawSecurityDescriptor]::new(
            "O:SYG:SYD:P(A;;$mask;;;SY)(A;;$mask;;;BA)(A;;$mask;;;IU)(A;;$mask;;;$($sid.Value))")
        $bytes = [byte[]]::new($descriptor.BinaryLength)
        $descriptor.GetBinaryForm($bytes, 0)
        New-ItemProperty -LiteralPath $appKey -Name $permission.Key -PropertyType Binary -Value $bytes | Out-Null
    }

    New-Item -Path $classKey -Value $name | Out-Null
    $created.Add($classKey)
    New-ItemProperty -LiteralPath $classKey -Name AppID -Value $appId | Out-Null
    New-Item -Path $localServerKey -Value ('"' + $server + '"') | Out-Null
    New-ItemProperty -LiteralPath $localServerKey -Name ServerExecutable -Value $server | Out-Null
} catch {
    for ($index = $created.Count - 1; $index -ge 0; --$index) {
        Remove-Item -LiteralPath $created[$index] -Recurse -Confirm:$false -ErrorAction Continue
    }
    throw
}
Write-Host "Registered $name. Run the probes from the normal, unelevated desktop."
