# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [ValidateSet('all', 'x64', 'x86')]
    [string] $Architecture = 'all',
    [ValidateSet('Debug', 'Release')]
    [string] $Configuration = 'Release',
    [string] $Mingw64Bin = '',
    [string] $Mingw32Bin = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repositoryRoot = [IO.Path]::GetFullPath(
    (Join-Path $PSScriptRoot '..\..\..'))
$toolchainRoot = Join-Path $repositoryRoot 'build\toolchains\mingw'
$buildRoot = Join-Path $repositoryRoot 'build\hosts\mingw'

function Resolve-MingwCompiler([string] $Target, [string] $Bin) {
    if ($Bin) {
        return (Resolve-Path -LiteralPath (Join-Path $Bin 'g++.exe')).Path
    }
    if ($Target -eq 'x64') {
        $commandName = 'x86_64-w64-mingw32-g++.exe'
        $candidates = @(
            (Join-Path $toolchainRoot 'x64\mingw64\bin'),
            'C:\msys64\ucrt64\bin',
            'C:\msys64\mingw64\bin'
        )
    } else {
        $commandName = 'i686-w64-mingw32-g++.exe'
        $candidates = @(
            (Join-Path $toolchainRoot 'x86\mingw32\bin'),
            'C:\msys64\mingw32\bin'
        )
    }
    $command = Get-Command $commandName -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    foreach ($candidate in $candidates) {
        $compiler = Join-Path $candidate 'g++.exe'
        if (Test-Path -LiteralPath $compiler -PathType Leaf) {
            return (Resolve-Path -LiteralPath $compiler).Path
        }
    }
    throw "MinGW-w64 GCC for $Target was not found. Specify -Mingw64Bin and -Mingw32Bin as needed."
}

$cmake = (Get-Command cmake -ErrorAction Stop).Source
$ctest = (Get-Command ctest -ErrorAction Stop).Source
$architectures = if ($Architecture -eq 'all') { @('x64', 'x86') } else { @($Architecture) }
$toolchains = foreach ($target in $architectures) {
    $binArgument = if ($target -eq 'x64') { $Mingw64Bin } else { $Mingw32Bin }
    $compiler = Resolve-MingwCompiler $target $binArgument
    $bin = Split-Path -Parent $compiler
    $make = Join-Path $bin 'mingw32-make.exe'
    if (-not (Test-Path -LiteralPath $make -PathType Leaf)) {
        throw "Required MinGW make executable was not found: $make"
    }
    [PSCustomObject]@{ Architecture = $target; Compiler = $compiler; Bin = $bin; Make = $make }
}

foreach ($toolchain in $toolchains) {
    $originalPath = $env:PATH
    try {
        $env:PATH = $toolchain.Bin + ';' + $originalPath
        $machine = & $toolchain.Compiler -dumpmachine
        if ($LASTEXITCODE -ne 0) {
            throw "MinGW target query failed with exit code $LASTEXITCODE."
        }
        $expected = if ($toolchain.Architecture -eq 'x64') {
            '^x86_64-w64-mingw32$'
        } else {
            '^i686-w64-mingw32$'
        }
        if ($machine -notmatch $expected) {
            throw "Expected $($toolchain.Architecture) MinGW-w64 GCC, but compiler target is '$machine'."
        }
        $buildDirectory = Join-Path $buildRoot $toolchain.Architecture
        & $cmake -S $PSScriptRoot -B $buildDirectory -G 'MinGW Makefiles' `
            "-DCMAKE_BUILD_TYPE=$Configuration" `
            "-DCMAKE_CXX_COMPILER=$($toolchain.Compiler)" `
            "-DCMAKE_MAKE_PROGRAM=$($toolchain.Make)"
        if ($LASTEXITCODE -ne 0) {
            throw "MinGW $($toolchain.Architecture) configure failed with exit code $LASTEXITCODE."
        }
        & $cmake --build $buildDirectory --target QiQiImeMinGWHost --parallel 2
        if ($LASTEXITCODE -ne 0) {
            throw "MinGW $($toolchain.Architecture) build failed with exit code $LASTEXITCODE."
        }
        & $ctest --test-dir $buildDirectory --output-on-failure `
            -R '^QiQiMinGWInputSmokeTest$'
        if ($LASTEXITCODE -ne 0) {
            throw "MinGW $($toolchain.Architecture) smoke test failed with exit code $LASTEXITCODE."
        }
        $executable = Join-Path $buildDirectory `
            "QiQiImeMinGWHost-$($toolchain.Architecture).exe"
        if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
            throw "The built input host was not found: $executable"
        }
        Write-Host "Built and smoke-tested: $executable"
    } finally {
        $env:PATH = $originalPath
    }
}
