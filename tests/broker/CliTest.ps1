# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $BrokerPath,
    [Parameter(Mandatory = $true)]
    [string] $ReaderPath,
    [Parameter(Mandatory = $true)]
    [string] $LauncherPath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$broker = (Resolve-Path `
        -LiteralPath $BrokerPath).Path
$reader = (Resolve-Path -LiteralPath $ReaderPath).Path
$launcher = (Resolve-Path -LiteralPath $LauncherPath).Path
$temporary = [IO.Path]::GetFullPath(
    (Join-Path `
        $env:TEMP `
        "qiqi-broker-cli-$PID-$([guid]::NewGuid())"))
New-Item `
    -ItemType Directory `
    -Path $temporary `
    -Force |
    Out-Null

function Invoke-BrokerCli {
    param(
        [string[]] $Arguments = @(),
        [string] $Executable = $broker
    )

    $sequence = [IO.Path]::GetFileNameWithoutExtension(
        [IO.Path]::GetRandomFileName())
    $stdout = Join-Path `
        $temporary `
        "$sequence.stdout.txt"
    $stderr = Join-Path `
        $temporary `
        "$sequence.stderr.txt"
    $process = Start-Process `
        -FilePath $Executable `
        -ArgumentList $Arguments `
        -RedirectStandardOutput $stdout `
        -RedirectStandardError $stderr `
        -WindowStyle Hidden `
        -Wait `
        -PassThru
    return [pscustomobject]@{
        ExitCode = $process.ExitCode
        Output = if (
            Test-Path `
                -LiteralPath $stdout `
                -PathType Leaf) {
            Get-Content `
                -LiteralPath $stdout `
                -Raw
        } else {
            ''
        }
        Error = if (
            Test-Path `
                -LiteralPath $stderr `
                -PathType Leaf) {
            Get-Content `
                -LiteralPath $stderr `
                -Raw
        } else {
            ''
        }
    }
}

try {
    $helpCases = @(
        [pscustomobject]@{
            Display = '<none>'
            Arguments = [string[]]@()
        }
        [pscustomobject]@{
            Display = '-h'
            Arguments = [string[]]@('-h')
        }
        [pscustomobject]@{
            Display = '--help'
            Arguments = [string[]]@('--help')
        }
        [pscustomobject]@{
            Display = '/Help'
            Arguments = [string[]]@('/Help')
        }
        [pscustomobject]@{
            Display = '/?'
            Arguments = [string[]]@('/?')
        })
    foreach ($case in $helpCases) {
        $result = Invoke-BrokerCli `
            -Arguments $case.Arguments
        if ($result.ExitCode -ne 0) {
            throw (
                "Broker CLI '$($case.Display)' exited " +
                "with code $($result.ExitCode).")
        }
        if ($result.Output -notmatch 'Usage:') {
            throw (
                "Broker CLI '$($case.Display)' " +
                'did not print usage.')
        }
    }

    $help = (
        Invoke-BrokerCli `
            -Arguments @('--help')).Output
    foreach ($alias in @(
            '/Embedding',
            '/RegisterServer',
            '/UnregisterServer',
            '/Shutdown',
            '--shutdown-all',
            '--reader',
            '/store-subkey=KEY',
            '/Help')) {
        if ($help -notmatch
                [regex]::Escape($alias)) {
            throw "Broker help is missing alias: $alias"
        }
    }

    $invalid = Invoke-BrokerCli `
        -Arguments @('--not-a-broker-option')
    if ($invalid.ExitCode -eq 0) {
        throw 'Broker accepted an unknown command-line option.'
    }
    if ($invalid.Output -notmatch 'Usage:') {
        throw 'Broker invalid-option path did not print usage.'
    }
    $invalidShutdown = Invoke-BrokerCli -Arguments @(
        '--reader', '--shutdown-all', "--store-subkey=Software\QiQiIME_BrokerCli_$PID")
    if ($invalidShutdown.ExitCode -eq 0) {
        throw 'Broker accepted a single endpoint with an all-endpoint shutdown.'
    }

    foreach ($path in @($broker, $reader, $launcher)) {
        $file = Get-Item -LiteralPath $path
        if ($file.VersionInfo.OriginalFilename -ne $file.Name) {
            throw "Executable resource name does not match $($file.Name)."
        }
    }
    $readerHelp = Invoke-BrokerCli -Executable $reader -Arguments @('--help')
    if ($readerHelp.ExitCode -ne 0 -or $readerHelp.Output -notmatch 'QiQiIMEConfigBrokerLow\.exe -Embedding' -or
        $readerHelp.Output -match '--register|--shutdown-all') {
        throw 'Reader help does not identify the dedicated executable and its restricted commands.'
    }
    $store = "--store-subkey=Software\QiQiIME_BrokerCli_$PID"
    $invalidReaderShutdown = Invoke-BrokerCli -Executable $reader -Arguments @('--shutdown-all', $store)
    if ($invalidReaderShutdown.ExitCode -eq 0 -or $invalidReaderShutdown.Output -notmatch 'Usage:') {
        throw 'Reader accepted an all-endpoint shutdown.'
    }
    $invalidDesktopReader = Invoke-BrokerCli -Arguments @('-Embedding', '--reader', $store)
    if ($invalidDesktopReader.ExitCode -eq 0 -or $invalidDesktopReader.Output -notmatch 'Usage:') {
        throw 'Desktop executable accepted startup as the Low reader.'
    }
    $launcherVersion = (Get-Item -LiteralPath $launcher).VersionInfo.ProductVersion
    $launcherHelp = Invoke-BrokerCli -Executable $launcher -Arguments @('--help')
    if ($launcherHelp.ExitCode -ne 0 -or $launcherHelp.Output -notmatch 'Usage:' -or
        $launcherHelp.Output -notmatch '--shutdown' -or
        $launcherHelp.Output -notmatch [regex]::Escape($launcherVersion)) {
        throw 'Launcher help did not print the executable version and shutdown command.'
    }
    $versionOnly = Invoke-BrokerCli -Executable $launcher -Arguments @('--version')
    if ($versionOnly.ExitCode -ne 0 -or $versionOnly.Output -match 'Usage:' -or
        $versionOnly.Output -notmatch [regex]::Escape($launcherVersion)) {
        throw 'Launcher version output was missing or included usage.'
    }
    $missingLauncher = Invoke-BrokerCli -Executable $launcher -Arguments @('--shutdown', $store)
    if ($missingLauncher.ExitCode -ne 0) { throw 'Launcher shutdown is not safe to repeat.' }
} finally {
    Remove-Item `
        -LiteralPath $temporary `
        -Recurse `
        -Force `
        -ErrorAction SilentlyContinue
}
