# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $BrokerPath,
    [Parameter(Mandatory)][string] $LauncherPath,
    [Parameter(Mandatory)][string] $LowLauncherPath,
    [Parameter(Mandatory)][string] $ProbePath,
    [string] $LowProbePath = $ProbePath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'helpers.ps1')
$serviceSessionId = 0
$currentProcess = [Diagnostics.Process]::GetCurrentProcess()
try { $interactive = $currentProcess.SessionId -ne $serviceSessionId } finally { $currentProcess.Dispose() }
if ((Test-QiQiAdministrator) -or -not $interactive) {
    Write-Host 'SKIP: write pull requires an unelevated desktop session.'
    exit 77
}

$id = [guid]::NewGuid().ToString('N')
$root = Join-Path $env:TEMP "qiqi-broker-pull-$id"
$subkey = "Software\QiQiIME_BrokerPull_$id"
$storeArgument = "--store-subkey=$subkey"
$previousLocal = $env:LOCALAPPDATA
$previousTestLocal = $env:QIQI_TEST_LOCALAPPDATA
$previousLog = [Environment]::GetEnvironmentVariable('QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG', 'Process')
$launcherProcess = $null
$delayedWrite = $null
$broker = Join-Path $root 'QiQiIMEConfigBroker.exe'
$launcher = Join-Path $root 'QiQiIMEBrokerLauncher.exe'
$producer = Join-Path $root 'QiQiIMEConfigBrokerLow.exe'
$otherProducer = Join-Path $root 'other\QiQiIMEConfigBrokerLow.exe'
$launcherStartupTimeoutSeconds = 10
$launcherStartupPollMs = 50
$launcherShutdownTimeoutMs = 5000
$targetPageSize = 7
$alternatePageSize = 8
$outOfRangePageSize = 10
$outOfRangeStatusBar = 2
$phraseCode = 'abcd'
$learnedPhrase = 'wiretest'
$noCommittedRevision = 0
$sOk = '0x00000000'
$revisionMismatch = '0x8007051A'
$invalidArgument = '0x80070057'
$accessDenied = '0x80070005'
$featureDisabled = '0x800704EC'

function Read-QuickSettings([string] $Mode = '--read-quick-settings') {
    $value = & $ProbePath $Mode $subkey
    if ($LASTEXITCODE -ne 0 -or
        $value -notmatch '^revision=(?<revision>\d+) page_size=(?<size>\d+) status_bar=(?<status>[01]) phrase_selection=(?<phrase>[01]) persistence=(?<persistence>[01])$') {
        throw "Could not read the isolated store ($Mode): $value"
    }
    return [pscustomobject]@{
        Revision = [uint64]$Matches.revision
        Size = [int]$Matches.size
        StatusBar = [int]$Matches.status
        PhraseSelection = [int]$Matches.phrase
        Persistence = [int]$Matches.persistence
    }
}

function Assert-QuickSettingsUnchanged($Expected, [string] $Context) {
    $actual = Read-QuickSettings
    if ($actual.Revision -ne $Expected.Revision -or $actual.Size -ne $Expected.Size -or
        $actual.StatusBar -ne $Expected.StatusBar -or $actual.PhraseSelection -ne $Expected.PhraseSelection -or
        $actual.Persistence -ne $Expected.Persistence) {
        throw "Settings changed during $Context. Expected: $Expected; actual: $actual."
    }
}

function ConvertFrom-TestWriteReceipt([string] $Output, [int] $ExitCode) {
    if ($Output -notmatch '^submit=(?<submit>0x[0-9A-F]{8}) hr=(?<hr>0x[0-9A-F]{8}) revision=(?<revision>\d+) notification=(?<notification>0x[0-9A-F]{8})$') {
        throw "Low producer did not report a receipt (exit=$ExitCode): $Output"
    }
    return [pscustomobject]@{
        Submit = $Matches.submit
        Result = $Matches.hr
        Notification = $Matches.notification
        Revision = [uint64]$Matches.revision
        ExitCode = $ExitCode
    }
}

function Send-TestWrite([string] $ProducerPath, [uint64] $Revision, [int] $PageSize, [int] $StatusBar) {
    $arguments = @($ProducerPath, '--relay-quick-settings', $subkey, $Revision, $PageSize)
    if ($PSBoundParameters.ContainsKey('StatusBar')) { $arguments += $StatusBar }
    $output = & $LowLauncherPath @arguments
    $exitCode = $LASTEXITCODE
    return ConvertFrom-TestWriteReceipt `
        ([string]::Join([Environment]::NewLine, [string[]] $output)) $exitCode
}

function Read-TestWriteReceipt([string] $Path, [int] $ExitCode) {
    $output = (Get-Content -LiteralPath $Path -Raw).TrimEnd()
    return ConvertFrom-TestWriteReceipt $output $ExitCode
}

function Stop-OwnedProgram([string] $Executable, [string] $Option) {
    $control = Start-Process -FilePath $Executable -ArgumentList @($Option, $storeArgument) -PassThru -Wait
    try {
        if ($control.ExitCode -ne 0) { throw "Shutdown $Option failed: $($control.ExitCode)." }
    } finally { $control.Dispose() }
}

function Assert-DisabledWrite($Snapshot) {
    if ($Snapshot.Persistence -ne 0) { throw 'The test preference is unexpectedly enabled.' }
    $denied = Send-TestWrite $producer $Snapshot.Revision $targetPageSize
    if ($denied.Submit -ne $sOk -or $denied.Result -ne $featureDisabled -or
        $denied.Revision -ne $noCommittedRevision -or $denied.ExitCode -eq 0) {
        throw "Disabled persistence did not return a rejection before the wake: $denied"
    }
    Assert-QuickSettingsUnchanged $Snapshot 'disabled persistence'
}

New-Item -ItemType Directory -Path $root | Out-Null
try {
    Copy-Item -LiteralPath $BrokerPath -Destination $broker
    Copy-Item -LiteralPath $LauncherPath -Destination $launcher
    Copy-Item -LiteralPath $LowProbePath -Destination $producer
    New-Item -ItemType Directory -Path (Split-Path -Parent $otherProducer) | Out-Null
    Copy-Item -LiteralPath $LowProbePath -Destination $otherProducer
    $env:LOCALAPPDATA = Join-Path $root 'local'
    $env:QIQI_TEST_LOCALAPPDATA = $env:LOCALAPPDATA
    $env:QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG = '1'
    $diagnostics = Join-Path $env:LOCALAPPDATA 'QiQiIME\ConfigBroker\broker-test.log'

    $disabled = Read-QuickSettings '--disable-test-persistence'
    Assert-DisabledWrite $disabled
    & $ProbePath '--check-disabled-writes' $subkey
    if ($LASTEXITCODE -ne 0) { throw "Disabled writer checks failed: $LASTEXITCODE." }
    $launcherProcess = Start-Process -FilePath $launcher -ArgumentList $storeArgument -PassThru
    if (!$launcherProcess.WaitForExit($launcherShutdownTimeoutMs) -or $launcherProcess.ExitCode -ne 0) {
        throw 'Launcher did not exit cleanly while the preference was disabled.'
    }
    if ((Test-Path -LiteralPath $diagnostics) -and (Read-QiQiBrokerLogTail -Path $diagnostics) -match 'Broker wake listener ready') {
        throw 'Launcher started listening without opt-in.'
    }
    $launcherProcess.Dispose()
    $launcherProcess = $null

    $before = Read-QuickSettings '--seed-quick-settings'
    & $ProbePath '--check-write-frames' $subkey
    if ($LASTEXITCODE -ne 0) { throw "Malformed-frame checks failed: $LASTEXITCODE." }
    $newSize = if ($before.Size -eq $targetPageSize) { $alternatePageSize } else { $targetPageSize }
    $newStatus = [int](-not $before.StatusBar)
    $delayedReceipt = Join-Path $root 'delayed-write.receipt'
    $delayedWrite = Start-Process -FilePath $LowLauncherPath `
        -ArgumentList @("`"$producer`"", '--relay-quick-settings', $subkey, $before.Revision, $newSize, $newStatus) `
        -RedirectStandardOutput $delayedReceipt -PassThru -NoNewWindow
    Start-Sleep -Milliseconds 500
    if ($delayedWrite.HasExited) {
        throw "The write did not wait for the delayed Launcher (exit=$($delayedWrite.ExitCode))."
    }
    if ((Read-QiQiBrokerLogTail -Path $diagnostics) -match 'Broker started ') {
        throw 'Writer started before the Launcher wake event existed.'
    }
    $launcherProcess = Start-Process -FilePath $launcher -ArgumentList $storeArgument -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds($launcherStartupTimeoutSeconds)
    do {
        if ($launcherProcess.HasExited) { throw "Launcher exited: $($launcherProcess.ExitCode)." }
        if ((Test-Path -LiteralPath $diagnostics) -and
            (Read-QiQiBrokerLogTail -Path $diagnostics) -match "Broker wake listener ready \(pid=$($launcherProcess.Id)\)") { break }
        if ([DateTime]::UtcNow -ge $deadline) { throw 'Launcher did not start listening.' }
        Start-Sleep -Milliseconds $launcherStartupPollMs
    } while ($true)
    if (!$delayedWrite.WaitForExit(30000)) {
        throw 'The delayed write did not finish after the Launcher became ready.'
    }
    $committed = Read-TestWriteReceipt $delayedReceipt $delayedWrite.ExitCode
    $delayedWrite.Dispose()
    $delayedWrite = $null
    $current = Read-QuickSettings
    if ($committed.ExitCode -ne 0 -or $committed.Submit -ne $sOk -or $committed.Result -ne $sOk -or
        $committed.Notification -ne $sOk -or $committed.Revision -ne ($before.Revision + 1) -or
        $committed.Revision -ne $current.Revision -or $current.Size -ne $newSize -or
        $current.StatusBar -ne $newStatus -or $current.PhraseSelection -ne $before.PhraseSelection) {
        throw "The two settings did not commit in one revision: $committed; current=$current"
    }
    $stale = Send-TestWrite $producer $before.Revision $before.Size $before.StatusBar
    if ($stale.Submit -ne $sOk -or $stale.Result -ne $revisionMismatch -or
        $stale.Revision -ne $noCommittedRevision -or $stale.ExitCode -eq 0) {
        throw "Stale request was not rejected: $stale"
    }
    Assert-QuickSettingsUnchanged $current 'stale batch rejection'
    foreach ($invalidFields in @(
        @{ Size = $outOfRangePageSize; StatusBar = $before.StatusBar }
        @{ Size = $before.Size; StatusBar = $outOfRangeStatusBar }
    )) {
        $invalid = Send-TestWrite $producer $current.Revision $invalidFields.Size $invalidFields.StatusBar
        if ($invalid.Submit -ne $sOk -or $invalid.Result -ne $invalidArgument -or
            $invalid.Revision -ne $noCommittedRevision -or $invalid.ExitCode -eq 0) {
            throw "An invalid field did not reject the whole batch: $invalid"
        }
        Assert-QuickSettingsUnchanged $current 'invalid batch rejection'
    }
    $logStart = (Get-Item -LiteralPath $diagnostics).Length
    $unauthorized = Send-TestWrite $otherProducer $current.Revision $before.Size $before.StatusBar
    $denial = Read-QiQiBrokerLogTail -Path $diagnostics -Start $logStart
    if ($unauthorized.ExitCode -eq 0 -or $unauthorized.Submit -eq $sOk -or $unauthorized.Revision -ne $noCommittedRevision -or
        $denial -notmatch "Write pull: commit.*$accessDenied") {
        throw "Unexpected outcome from a same-name producer outside the writer directory: $unauthorized"
    }
    Assert-QuickSettingsUnchanged $current 'unauthorized producer rejection'

    $learned = & $LowLauncherPath $producer '--relay-phrase' $subkey $phraseCode $learnedPhrase
    if ($LASTEXITCODE -ne 0 -or $learned -notmatch '^baseline=\{[0-9A-Fa-f-]+\} sequence=[1-9]\d*$') {
        throw "Phrase learning did not return a committed dictionary version: $learned"
    }
    $reopened = & $ProbePath '--read-learned-phrase' $subkey $phraseCode $learnedPhrase
    if ($LASTEXITCODE -ne 0 -or $reopened -cne $learned) {
        throw "Phrase learning receipt did not match the persisted version: $learned; read back: $reopened"
    }
    Assert-QuickSettingsUnchanged $current 'phrase learning'
    $single = Send-TestWrite $producer $current.Revision $before.Size
    $afterSingle = Read-QuickSettings
    if ($single.ExitCode -ne 0 -or $single.Submit -ne $sOk -or
        $single.Result -ne $sOk -or $single.Revision -ne ($current.Revision + 1) -or
        $single.Revision -ne $afterSingle.Revision -or $afterSingle.Size -ne $before.Size -or
        $afterSingle.StatusBar -ne $current.StatusBar -or $afterSingle.PhraseSelection -ne $current.PhraseSelection) {
        throw 'Single-field quick settings did not preserve other fields.'
    }

    $localState = Join-Path $root 'packaged-probe-files'
    New-Item -ItemType Directory -Path $localState | Out-Null
    foreach ($action in @('', 'learn', 'pin', 'unpin', 'delete', 'block', 'menu')) {
        $stageArgs = @('--stage-uwp-write', $subkey, $localState)
        $checks = @('--verify-uwp-write')
        if ($action) { $stageArgs += $action }
        else { $checks += '--verify-uwp-stale' }
        & $ProbePath @stageArgs
        if ($LASTEXITCODE -ne 0) { throw "Could not stage the packaged probe request ($action): $LASTEXITCODE." }
        foreach ($check in $checks) {
            $relay = Start-Process -FilePath $LowLauncherPath `
                -ArgumentList @("`"$producer`"", '--relay-uwp-files', $subkey, "`"$localState`"") `
                -RedirectStandardOutput (Join-Path $localState 'write-relay.receipt') -Wait -PassThru -NoNewWindow
            try {
                if ($relay.ExitCode -ne 0) { throw "No receipt for the staged request ($action): $($relay.ExitCode)." }
            } finally { $relay.Dispose() }
            & $ProbePath $check $subkey $localState
            if ($LASTEXITCODE -ne 0) {
                $tail = if (Test-Path -LiteralPath $diagnostics) {
                    Read-QiQiBrokerLogTail -Path $diagnostics
                } else {
                    'No Broker diagnostic log was written.'
                }
                throw "The packaged probe file verifier failed ($action $check): $LASTEXITCODE.`n$tail"
            }
        }
    }
    if (Test-Path -LiteralPath (Join-Path $env:LOCALAPPDATA 'QiQiIME\user_dict.txt')) {
        throw 'User dictionary edits escaped the pull fixture directory.'
    }
    $disabled = Read-QuickSettings '--disable-test-persistence'
    if (!$launcherProcess.WaitForExit($launcherShutdownTimeoutMs) -or $launcherProcess.ExitCode -ne 0) {
        throw 'The existing Launcher did not stop after opt-out.'
    }
    Assert-DisabledWrite $disabled
    Write-Host '[PASS] Default off denies relay writes; opting out stops the listener without undoing saved data.'
    Write-Host "[PASS] Submit committed both quick settings in one revision ($($before.Revision) -> $($committed.Revision))."
    Write-Host '[PASS] Submit returned transport status separately from the rejection receipts; invalid batches did not change the store.'
    Write-Host "[PASS] The same wire protocol persisted phrase learning and returned $learned without a config revision change."
    Write-Host '[PASS] A Launcher started after submit was retried only until wake; stale revision, invalid value, and wrong peer image were rejected.'
} finally {
    try {
        if ($delayedWrite) {
            try {
                if (!$delayedWrite.HasExited) {
                    Stop-Process -Id $delayedWrite.Id
                    [void] $delayedWrite.WaitForExit(5000)
                }
            } finally {
                $delayedWrite.Dispose()
            }
        }
        if ($launcherProcess) {
            try {
                Stop-OwnedProgram $launcher '--shutdown'
                if (!$launcherProcess.WaitForExit($launcherShutdownTimeoutMs)) { throw 'Isolated launcher did not stop.' }
            } finally {
                $launcherProcess.Dispose()
                Stop-OwnedProgram $broker '--shutdown-all'
            }
        }
    } finally {
        [Environment]::SetEnvironmentVariable('LOCALAPPDATA', $previousLocal, 'Process')
        [Environment]::SetEnvironmentVariable('QIQI_TEST_LOCALAPPDATA', $previousTestLocal, 'Process')
        [Environment]::SetEnvironmentVariable('QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG', $previousLog, 'Process')
        $key = "Registry::HKEY_CURRENT_USER\$subkey"
        if (Test-Path -LiteralPath $key) { Remove-Item -LiteralPath $key -Recurse }
        Remove-Item -LiteralPath $root -Recurse
    }
}
