# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',

    [string]$VisualStudioGenerator = 'Visual Studio 18 2026'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$hostRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$repositoryRoot = Resolve-Path (Join-Path $hostRoot '..\..\..')
$buildRoot = Join-Path $repositoryRoot "build\hosts\uiless\x64"

& cmake -S $hostRoot -B $buildRoot -G $VisualStudioGenerator -A x64
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed: $LASTEXITCODE"
}

& cmake --build $buildRoot --config $Configuration --target QiQiUilessBridge QiQiUilessBridgeSmoke --parallel 2
if ($LASTEXITCODE -ne 0) {
    throw "Bridge build failed: $LASTEXITCODE"
}

& ctest --test-dir $buildRoot -C $Configuration --output-on-failure -R QiQiUilessBridgeApiSmoke
if ($LASTEXITCODE -ne 0) {
    throw "Bridge API smoke test failed: $LASTEXITCODE"
}

$outputRoot = Join-Path $buildRoot $Configuration
$nativeOutput = @(
    [pscustomobject]@{
        Source = Join-Path $outputRoot 'QiQiUilessBridge.dll'
        Destination = Join-Path $hostRoot '..\unity\Assets\Plugins\Windows\x86_64\QiQiUilessBridge.dll'
    },
    [pscustomobject]@{
        Source = Join-Path $outputRoot 'QiQiUilessBridge.dll'
        Destination = Join-Path $hostRoot '..\unreal\ThirdParty\QiQiUiless\Win64\QiQiUilessBridge.dll'
    },
    [pscustomobject]@{
        Source = Join-Path $outputRoot 'QiQiUilessBridge.lib'
        Destination = Join-Path $hostRoot '..\unreal\ThirdParty\QiQiUiless\Win64\QiQiUilessBridge.lib'
    }
)

foreach ($file in $nativeOutput) {
    if (-not (Test-Path -LiteralPath $file.Source -PathType Leaf)) {
        throw "Missing bridge output: $($file.Source)"
    }
    $destinationDirectory = Split-Path -Parent $file.Destination
    New-Item -ItemType Directory -Force -Path $destinationDirectory | Out-Null
    Copy-Item -LiteralPath $file.Source -Destination $file.Destination -Force
}

Write-Host "Built and deployed QiQiUilessBridge ($Configuration)."
