# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $BrokerPath,
    [Parameter(Mandatory = $true)]
    [string] $ReaderPath,
    [Parameter(Mandatory = $true)]
    [string] $WakePath,
    [Parameter(Mandatory = $true)]
    [string] $LaunchLowPath,
    [Parameter(Mandatory = $true)]
    [string] $ProbePath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path `
        $PSScriptRoot `
        'helpers.ps1')

$broker =
    (Resolve-Path `
        -LiteralPath $BrokerPath).Path
$readerExecutable = (Resolve-Path -LiteralPath $ReaderPath).Path
$wakeExecutable = (Resolve-Path -LiteralPath $WakePath).Path
$launchLow =
    (Resolve-Path `
        -LiteralPath $LaunchLowPath).Path
$probe =
    (Resolve-Path `
        -LiteralPath $ProbePath).Path
$subkey =
    "Software\QiQiIME_BrokerHandoffControl_$PID"
$diagnosticLog = Join-Path `
    $env:LOCALAPPDATA `
    'QiQiIME\ConfigBroker\broker-test.log'
$diagnosticLogStart = if (
    Test-Path `
        -LiteralPath $diagnosticLog `
        -PathType Leaf
) {
    (Get-Item `
        -LiteralPath $diagnosticLog).Length
} else {
    0
}
$previousDiagnosticLog =
    [Environment]::GetEnvironmentVariable(
        'QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG',
        'Process')
$previousTestStoreSubkey =
    [Environment]::GetEnvironmentVariable(
        'QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY',
        'Process')
$lowBrokerProcess = $null
$mediumBrokerProcess = $null
$readerBrokerProcess = $null
$wakeProcess = $null

function Get-TestBroker {
    param([int[]] $ExceptProcessId = @())

    return Get-CimInstance `
        Win32_Process `
        -Filter "Name = 'QiQiIMEConfigBroker.exe'" `
        -ErrorAction SilentlyContinue |
        Where-Object {
            $_.ProcessId -notin $ExceptProcessId -and
            $_.ExecutablePath -eq $broker -and
            (Get-QiQiTestStoreSubkey $_.CommandLine) -eq $subkey
        } |
        Select-Object -First 1
}

function Wait-TestBroker {
    param([int[]] $ExceptProcessId = @())

    $deadline =
        [DateTime]::UtcNow.AddSeconds(15)
    do {
        $process =
            Get-TestBroker `
                -ExceptProcessId $ExceptProcessId
        if (-not $process) {
            Start-Sleep `
                -Milliseconds 50
        }
    } while (
        -not $process -and
        [DateTime]::UtcNow -lt $deadline)
    if (-not $process) {
        throw 'Replacement Broker did not start.'
    }
    return Get-Process `
        -Id $process.ProcessId
}

function Assert-BrokerIntegrity {
    param(
        [int] $ProcessId,
        [int] $IntegrityRid
    )

    $deadline =
        [DateTime]::UtcNow.AddSeconds(15)
    do {
        $tail =
            Read-QiQiBrokerLogTail `
                -Path $diagnosticLog `
                -Start $diagnosticLogStart
        $pattern =
            'Broker started .*' +
            "integrity_rid=$IntegrityRid, " +
            "pid=$ProcessId\)"
        if ($tail -match $pattern) {
            return
        }
        Start-Sleep `
            -Milliseconds 50
    } while (
        [DateTime]::UtcNow -lt $deadline)
    throw (
        "Broker PID $ProcessId did not report " +
        "integrity RID $IntegrityRid.")
}

function Stop-TestBroker {
    param([switch] $Reader, [switch] $All)

    $verb = if ($All) { '--shutdown-all' } else { '--shutdown' }
    $arguments = @($verb, "--store-subkey=$subkey")
    if ($Reader) { $arguments += '--reader' }
    $shutdown =
        Start-Process `
            -FilePath $broker `
            -ArgumentList $arguments `
            -WindowStyle Hidden `
            -Wait `
            -PassThru
    try {
        if ($shutdown.ExitCode -ne 0) {
            throw "Broker shutdown failed with exit code $($shutdown.ExitCode)."
        }
    } finally {
        $shutdown.Dispose()
    }
}

function Wait-TestWakeListener {
    param([Diagnostics.Process] $Process)

    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ($Process.HasExited) { throw "Broker launcher exited during startup: $($Process.ExitCode)." }
        $tail = Read-QiQiBrokerLogTail -Path $diagnosticLog -Start $diagnosticLogStart
        if ($tail -match "Broker wake listener ready \(pid=$($Process.Id)\)") { return }
        Start-Sleep -Milliseconds 50
    }
    throw 'Broker launcher did not create its wake event.'
}

function Stop-TestWakeListener {
    param([Diagnostics.Process] $Process)

    $shutdown = Start-Process -FilePath $wakeExecutable -ArgumentList @('--shutdown', "--store-subkey=$subkey") `
        -WindowStyle Hidden -Wait -PassThru
    try {
        if ($shutdown.ExitCode -ne 0 -or !$Process.WaitForExit(5000)) {
            throw 'Broker launcher did not shut down cleanly.'
        }
    } finally { $shutdown.Dispose() }
}

try {
    $env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG = '1'
    $env:QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY =
        $subkey

    # The launcher verifies the Low token and the endpoint's Ready event, not file logging.
    $readerBrokerProcess = Start-QiQiTestLowBroker -LaunchLowPath $launchLow -BrokerPath $readerExecutable -Subkey $subkey
    if ($readerBrokerProcess.ProcessName -ne 'QiQiIMEConfigBrokerLow') {
        throw 'The ready Low reader did not use the dedicated executable.'
    }
    $lowBrokerProcess = Start-QiQiTestLowBroker -LaunchLowPath $launchLow -BrokerPath $broker -Subkey $subkey
    $lowPid = $lowBrokerProcess.Id

    & $probe '--handoff-control'
    if ($LASTEXITCODE -ne 0) {
        throw (
            'Low-to-Medium handoff failed with exit code ' +
            "$LASTEXITCODE.")
    }
    if (-not
            $lowBrokerProcess.WaitForExit(
                5000)) {
        throw 'Low Broker did not exit during handoff.'
    }
    $mediumBrokerProcess =
        Wait-TestBroker `
            -ExceptProcessId $lowPid
    Assert-BrokerIntegrity `
        -ProcessId $mediumBrokerProcess.Id `
        -IntegrityRid 8192

    Stop-TestBroker
    if (-not
            $mediumBrokerProcess.WaitForExit(
                5000)) {
        throw 'Medium Broker did not stop.'
    }
    $mediumBrokerProcess.Dispose()
    $mediumBrokerProcess = $null

    & $probe '--handoff-control'
    if ($LASTEXITCODE -ne 0) {
        throw (
            'Missing-Broker handoff failed with exit code ' +
            "$LASTEXITCODE.")
    }
    $mediumBrokerProcess =
        Wait-TestBroker
    Assert-BrokerIntegrity `
        -ProcessId $mediumBrokerProcess.Id `
        -IntegrityRid 8192
    $replacementPid =
        $mediumBrokerProcess.Id

    & $probe '--handoff-control'
    if ($LASTEXITCODE -ne 0) {
        throw (
            'Writable-Broker handoff failed with exit code ' +
            "$LASTEXITCODE.")
    }
    $unchangedProcess =
        Get-TestBroker
    if (-not $unchangedProcess -or
            $unchangedProcess.ProcessId -ne
                $replacementPid) {
        throw (
            'Writable-Broker fast path replaced ' +
            'the active Broker.')
    }
    if ($readerBrokerProcess.HasExited) {
        throw 'Desktop handoff or restart stopped the independent Low reader.'
    }
    $oldReaderPid = $readerBrokerProcess.Id
    Stop-TestBroker -Reader
    if (!$readerBrokerProcess.WaitForExit(5000) -or $mediumBrokerProcess.HasExited) {
        throw 'Stopping the Low reader did not leave the Medium Broker running.'
    }
    $readerBrokerProcess.Dispose()
    $readerBrokerProcess = $null
    $readerBrokerProcess = Start-QiQiTestLowBroker -LaunchLowPath $launchLow -BrokerPath $readerExecutable -Subkey $subkey
    if ($readerBrokerProcess.Id -eq $oldReaderPid -or $mediumBrokerProcess.HasExited) {
        throw 'A new Low reader did not start beside the running Medium Broker.'
    }

    $currentProcess = [Diagnostics.Process]::GetCurrentProcess()
    try { $interactive = $currentProcess.SessionId -ne 0 } finally { $currentProcess.Dispose() }
    if ((Test-QiQiAdministrator) -or -not $interactive) {
        Write-Host 'SKIP wake arm: the Broker launcher requires an unelevated interactive desktop session.'
    } else {
        Stop-TestBroker
        if (!$mediumBrokerProcess.WaitForExit(5000)) { throw 'Medium did not stop before the wake arm.' }
        $mediumBrokerProcess.Dispose()
        $mediumBrokerProcess = $null
        $wakeProcess = Start-Process -FilePath $wakeExecutable -ArgumentList "--store-subkey=$subkey" `
            -WindowStyle Hidden -PassThru
        Wait-TestWakeListener -Process $wakeProcess
        if (Get-TestBroker) { throw 'The launcher started the desktop writer before a wake signal.' }
        & $launchLow $probe '--wake-writer' $subkey
        if ($LASTEXITCODE -ne 0) { throw "Low wake probe failed: $LASTEXITCODE." }
        $mediumBrokerProcess = Wait-TestBroker
        Assert-BrokerIntegrity -ProcessId $mediumBrokerProcess.Id -IntegrityRid 8192
        if ($readerBrokerProcess.HasExited) { throw 'Cold wake stopped the Low Reader.' }
        Stop-TestWakeListener -Process $wakeProcess
        $wakeProcess.Dispose()
        $wakeProcess = $null
        if ($mediumBrokerProcess.HasExited -or $readerBrokerProcess.HasExited) {
            throw 'Launcher shutdown also stopped a Broker endpoint.'
        }
        Write-Host '[PASS] Low wake started a separate Medium writer, while leaving the Reader running.'
    }

    Write-Host (
        '[PASS] Broker control handoff covered ' +
        'Low stop, missing start, writable fast path and independent reader restart.')
} finally {
    try {
        if ($wakeProcess) {
            try {
                Stop-TestWakeListener -Process $wakeProcess
            } finally { $wakeProcess.Dispose() }
        }
    } finally {
        Stop-TestBroker -All
    }
    if ($readerBrokerProcess) {
        try {
            if (!$readerBrokerProcess.WaitForExit(5000)) { throw 'Low reader did not exit in cleanup.' }
        } finally {
            $readerBrokerProcess.Dispose()
        }
    }
    foreach ($process in @($mediumBrokerProcess, $lowBrokerProcess)) {
        if ($process) {
            try {
                if (!$process.WaitForExit(5000)) { throw "Broker PID $($process.Id) did not exit in cleanup." }
            } finally {
                $process.Dispose()
            }
        }
    }
    if ($previousDiagnosticLog) {
        $env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG =
            $previousDiagnosticLog
    } else {
        Remove-Item `
            Env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG `
            -ErrorAction SilentlyContinue
    }
    if ($previousTestStoreSubkey) {
        $env:QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY =
            $previousTestStoreSubkey
    } else {
        Remove-Item `
            Env:QIQI_CONFIG_BROKER_TEST_STORE_SUBKEY `
            -ErrorAction SilentlyContinue
    }
    Remove-Item `
        -LiteralPath "Registry::HKEY_CURRENT_USER\$subkey" `
        -Recurse `
        -Force `
        -ErrorAction SilentlyContinue
}
