# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$BaselineExecutable,
    [Parameter(Mandatory = $true)]
    [string]$InstrumentedExecutable,
    [ValidateSet('check', 'benchmark')]
    [string]$Profile = 'check',
    [Parameter(Mandatory = $true)]
    [string]$Output
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

function Invoke-MemoryBenchmark {
    param([string]$Executable, [string]$ReportPath)
    & $Executable "--$Profile" '--report' $ReportPath | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -eq 77) {
        Write-Warning 'Private in-process Metrics capture is unavailable; this measurement is not a pass.'
        exit 77
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Input memory benchmark failed with exit code $LASTEXITCODE."
    }
    $report = Get-Content -LiteralPath $ReportPath -Raw | ConvertFrom-Json
    if ($report.schema -ne 1 -or $report.kind -ne 'input_memory' -or $report.profile -ne $Profile) {
        throw 'Unexpected input memory report shape.'
    }
    return $report
}

function Find-InputCase {
    param($Report, [string]$Metrics, [string]$Counter, [string]$Id)
    $mode = $Report.PSObject.Properties[$Metrics].Value
    $cases = $mode.PSObject.Properties[$Counter].Value
    $selected = @($cases | Where-Object { $_.id -eq $Id })
    if ($selected.Count -ne 1) { throw 'Missing or duplicate input memory case.' }
    return $selected[0]
}

function Get-MeasurementRatio {
    param([double]$Numerator, [double]$Denominator)
    if ($Denominator -le 0 -or $Numerator -lt 0) { throw 'Invalid timing ratio input.' }
    return $Numerator / $Denominator
}

$outputPath = [System.IO.Path]::GetFullPath($Output)
$directory = Split-Path -Parent $outputPath
New-Item -ItemType Directory -Path $directory -Force | Out-Null
$baseline = Invoke-MemoryBenchmark $BaselineExecutable "$outputPath.baseline.json"
$instrumented = Invoke-MemoryBenchmark $InstrumentedExecutable "$outputPath.instrumented.json"
if ($baseline.allocation_instrumented -or -not $instrumented.allocation_instrumented -or
    $baseline.environment.architecture -ne $instrumented.environment.architecture -or
    $baseline.fixture.dictionary_sha256 -ne $instrumented.fixture.dictionary_sha256) {
    throw 'Baseline and instrumented measurements do not have matching conditions.'
}
$observerRatios = @(
    foreach ($metrics in @('metrics_off', 'metrics_on')) {
        foreach ($id in @('normal', 'delayed')) {
            $plain = Find-InputCase $baseline $metrics 'counter_disabled' $id
            $wrapper = Find-InputCase $instrumented $metrics 'counter_disabled' $id
            $counter = Find-InputCase $instrumented $metrics 'counter_enabled' $id
            if ($plain.keys -ne $wrapper.keys -or $plain.keys -ne $counter.keys) {
                throw 'Instrumentation comparisons have different input counts.'
            }
            [ordered]@{
                workload = $id
                metrics = $metrics
                key_allocator_wrapper_p95_ratio = Get-MeasurementRatio $wrapper.key.latency_ns.p95 $plain.key.latency_ns.p95
                edit_allocator_wrapper_p95_ratio = Get-MeasurementRatio $wrapper.edit.latency_ns.p95 $plain.edit.latency_ns.p95
                key_counter_p95_ratio = Get-MeasurementRatio $counter.key.latency_ns.p95 $wrapper.key.latency_ns.p95
                edit_counter_p95_ratio = Get-MeasurementRatio $counter.edit.latency_ns.p95 $wrapper.edit.latency_ns.p95
            }
        }
    }
)
$metricRatios = @(
    foreach ($binary in @('baseline', 'instrumented')) {
        $report = if ($binary -eq 'baseline') { $baseline } else { $instrumented }
        $counters = if ($binary -eq 'baseline') { @('counter_disabled') } else { @('counter_disabled', 'counter_enabled') }
        foreach ($counter in $counters) {
            foreach ($id in @('normal', 'delayed')) {
                $off = Find-InputCase $report 'metrics_off' $counter $id
                $on = Find-InputCase $report 'metrics_on' $counter $id
                [ordered]@{
                    binary = $binary
                    counter = $counter
                    workload = $id
                    key_metrics_p95_ratio = Get-MeasurementRatio $on.key.latency_ns.p95 $off.key.latency_ns.p95
                    edit_metrics_p95_ratio = Get-MeasurementRatio $on.edit.latency_ns.p95 $off.edit.latency_ns.p95
                }
            }
        }
    }
)
$combined = [ordered]@{
    schema = 1
    kind = 'input_memory_comparison'
    profile = $Profile
    timing_gate = $false
    interpretation = 'Empirical paired-process observations on a shared machine, not a performance or leak guarantee.'
    allocator_observer_overhead = $observerRatios
    metrics_overhead = $metricRatios
    baseline = $baseline
    instrumented = $instrumented
}
$combined | ConvertTo-Json -Depth 64 | Set-Content -LiteralPath $outputPath -Encoding utf8
Write-Host '[PASS] Input allocation, retained-queue, heap and observer-overhead measurements completed.'
