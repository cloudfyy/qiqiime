# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [ValidateSet(
        'Debug',
        'Release',
        'MinSizeRel',
        'RelWithDebInfo')]
    [string] $Configuration = 'Release',
    [string] $X64BuildDirectory = (Join-Path `
            $PSScriptRoot `
            '..\..\build\x64'),
    [string] $X86BuildDirectory = (Join-Path `
            $PSScriptRoot `
            '..\..\build\x86')
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path `
        $PSScriptRoot `
        'helpers.ps1')

$x64Build = (Resolve-Path -LiteralPath $X64BuildDirectory).Path
$x86Build = (Resolve-Path -LiteralPath $X86BuildDirectory).Path
$broker = Join-Path $x64Build "$Configuration\QiQiIMEConfigBroker.exe"
$reader = Join-Path $x64Build "$Configuration\QiQiIMEConfigBrokerLow.exe"
$proxy32 = Join-Path $x86Build "$Configuration\QiQiIMEConfigProxy.dll"
$probe32 = Join-Path $x86Build "$Configuration\qiqi_broker_probe.exe"
$launchLow = Join-Path $x64Build "$Configuration\qiqi_broker_launchlow.exe"
$subkey = "Software\QiQiIME_CrossArchDcom_$PID"
$dataDirectory = Join-Path `
    $env:TEMP `
    "qiqi-cross-data-$PID"
$dataPath = Join-Path `
    $dataDirectory `
    'user-dict.txt'
$diagnosticLog = Join-Path `
    $env:LOCALAPPDATA `
    'QiQiIME\ConfigBroker\broker-test.log'
$diagnosticLogStart = if (
    Test-Path -LiteralPath $diagnosticLog -PathType Leaf
) {
    (Get-Item -LiteralPath $diagnosticLog).Length
} else {
    0
}

foreach ($file in @($broker, $reader, $proxy32, $probe32, $launchLow)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required cross-architecture file was not found: $file"
    }
}

$previousPerUser = [Environment]::GetEnvironmentVariable(
    'QIQI_CONFIG_BROKER_PER_USER',
    'Process')
$previousProxy32 = [Environment]::GetEnvironmentVariable(
    'QIQI_CONFIG_BROKER_PROXY32_PATH',
    'Process')
$previousDiagnosticLog = [Environment]::GetEnvironmentVariable(
    'QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG',
    'Process')
$previousTestStore = [Environment]::GetEnvironmentVariable(
    'QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY',
    'Process')

if ((Test-QiQiBrokerRegistrationPresent -Hive LocalMachine) -or
    (Test-QiQiBrokerRegistrationPresent -Hive CurrentUser)) {
    Write-Host 'SKIP: the shared Broker CLSID is already registered; the cross-architecture fixture needs both endpoints.'
    exit 77
}
$useMachineRegistration = Test-QiQiAdministrator
if ($useMachineRegistration) {
    Assert-QiQiBrokerMachineRegistrationAbsent `
        -FailurePrefix (
            'Elevated cross-architecture test refuses to ' +
            'overwrite an existing machine registration:')
}

function Get-TestRevision {
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet('--reader-revision', '--save-revision')]
        [string] $Mode
    )

    $output = if ($Mode -eq '--reader-revision') {
        & $launchLow $probe32 $Mode
    } else {
        & $probe32 $Mode
    }
    if ($LASTEXITCODE -ne 0) {
        throw "x86 probe $Mode failed with exit code $LASTEXITCODE."
    }
    [uint64]$revision = 0
    if (-not [uint64]::TryParse(($output -join "`n"), [ref]$revision) -or $revision -eq 0) {
        throw "x86 probe $Mode did not report a valid revision: $output"
    }
    return $revision
}

try {
    if ($useMachineRegistration) {
        Remove-Item `
            Env:QIQI_CONFIG_BROKER_PER_USER `
            -ErrorAction SilentlyContinue
    } else {
        $env:QIQI_CONFIG_BROKER_PER_USER = '1'
    }
    $env:QIQI_CONFIG_BROKER_PROXY32_PATH = $proxy32
    $env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG = '1'
    $env:QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY = $subkey
    $registration = Start-Process `
        -FilePath $broker `
        -ArgumentList @(
            '--register'
            "--store-subkey=$subkey") `
        -WindowStyle Hidden `
        -Wait `
        -PassThru
    if ($registration.ExitCode -ne 0) {
        throw "Cross-view registration failed: $($registration.ExitCode)."
    }

    $previousRevision = $null
    foreach ($order in @('DesktopFirst', 'ReaderFirst')) {
        $server = $null
        $readerProcess = $null
        try {
            # The first arm seeds the private store; both endpoints stop before the second arm.
            if ($order -eq 'ReaderFirst') {
                $readerProcess = Start-QiQiTestLowBroker -LaunchLowPath $launchLow -BrokerPath $reader -Subkey $subkey
                $before = Get-TestRevision -Mode '--reader-revision'
                if ($before -ne $previousRevision) {
                    throw "Low Reader returned $before with the desktop endpoint stopped; expected $previousRevision."
                }
            }

            $server = Start-Process `
                -FilePath $broker `
                -ArgumentList @(
                    '-Embedding',
                    "--store-subkey=$subkey") `
                -WindowStyle Hidden `
                -PassThru
            Wait-QiQiBrokerReady -Process $server -DiagnosticLog $diagnosticLog -DiagnosticLogStart $diagnosticLogStart

            if ($order -eq 'DesktopFirst') {
                & $probe32 '--data-mutation' $dataPath
                if ($LASTEXITCODE -ne 0) {
                    throw "x86 data mutation failed with exit code $LASTEXITCODE."
                }
                $readerProcess = Start-QiQiTestLowBroker -LaunchLowPath $launchLow -BrokerPath $reader -Subkey $subkey
                $before = Get-TestRevision -Mode '--reader-revision'
            }

            $expected = Get-TestRevision -Mode '--save-revision'
            $observed = Get-TestRevision -Mode '--reader-revision'
            if ($expected -le $before -or $observed -ne $expected) {
                throw "${order}: config revision was $before, committed $expected, Low Reader returned $observed."
            }
            if ($server.HasExited -or $readerProcess.HasExited) {
                throw "${order}: a Broker process exited during the write/read cycle."
            }
            $previousRevision = $expected
            Write-Host "[PASS] ${order}: x86 client, x64 Desktop PID $($server.Id), x64 Low PID $($readerProcess.Id), revision $before -> $observed."
        } finally {
            try {
                Stop-QiQiExistingBroker -StoreSubkey $subkey
                foreach ($process in @($server, $readerProcess)) {
                    if ($process -and -not $process.WaitForExit(5000)) {
                        throw "Test Broker PID $($process.Id) did not exit."
                    }
                }
            } finally {
                foreach ($process in @($server, $readerProcess)) {
                    if ($process) { $process.Dispose() }
                }
            }
        }
    }
} finally {
    $unregister = Start-Process `
        -FilePath $broker `
        -ArgumentList '--unregister' `
        -WindowStyle Hidden `
        -Wait `
        -PassThru
    if ($unregister.ExitCode -ne 0) {
        Write-Warning "Cross-view unregister exited with code $($unregister.ExitCode)."
    }
    Remove-Item `
        -LiteralPath "Registry::HKEY_CURRENT_USER\$subkey" `
        -Recurse `
        -Force `
        -ErrorAction SilentlyContinue
    Remove-Item `
        -LiteralPath $dataDirectory `
        -Recurse `
        -Force `
        -ErrorAction SilentlyContinue
    if ($previousPerUser) {
        $env:QIQI_CONFIG_BROKER_PER_USER =
            $previousPerUser
    } else {
        Remove-Item Env:QIQI_CONFIG_BROKER_PER_USER `
            -ErrorAction SilentlyContinue
    }
    if ($previousProxy32) {
        $env:QIQI_CONFIG_BROKER_PROXY32_PATH =
            $previousProxy32
    } else {
        Remove-Item Env:QIQI_CONFIG_BROKER_PROXY32_PATH `
            -ErrorAction SilentlyContinue
    }
    if ($previousDiagnosticLog) {
        $env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG =
            $previousDiagnosticLog
    } else {
        Remove-Item Env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG `
            -ErrorAction SilentlyContinue
    }
    [Environment]::SetEnvironmentVariable('QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY', $previousTestStore, 'Process')
    if ($useMachineRegistration) {
        Assert-QiQiBrokerMachineRegistrationAbsent `
            -FailurePrefix (
                'Broker unregister left a machine registration:')
    }
    if (Test-QiQiBrokerRegistrationPresent -Hive CurrentUser) {
        throw 'Cross-architecture cleanup left a per-user Broker registration.'
    }
}
