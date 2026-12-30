# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

# Build, test, and optionally package both x64 and x86 (Win32) architectures for QiQi Wubi IME
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1
#   powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1 -SkipTests
#   powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1 -Package
#   powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1 -Package -TestRegex '^QiQiDictManagerTest$'
param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [string]$Generator = "",
    [string]$TestRegex = "",
    [switch]$Package,
    [switch]$SkipTests
)

. (Join-Path $PSScriptRoot "common.ps1")
if ([string]::IsNullOrWhiteSpace($Generator)) {
    $Generator = Get-QiQiDefaultVsGenerator
}

$targets = @(Get-QiQiBuildTargets)
foreach ($t in $targets) {
    $cacheFile = Join-Path $t.BuildDir "CMakeCache.txt"
    $configuredTriplet = if (Test-Path $cacheFile) {
        $line = Select-String -LiteralPath $cacheFile -Pattern '^VCPKG_TARGET_TRIPLET:[^=]*=(.*)$' |
            Select-Object -First 1
        if ($line) { $line.Matches[0].Groups[1].Value }
    }
    if (-not (Test-Path $cacheFile) -or $configuredTriplet -ne $t.Triplet) {
        Write-QiQiStep "Configuring $($t.Name) ($($t.Arch))"
        & cmake -S $QiQiRepoRoot -B $t.BuildDir -G $Generator -A $t.Arch `
            -D "VCPKG_TARGET_TRIPLET=$($t.Triplet)"
        if ($LASTEXITCODE -ne 0) {
            $configureExitCode = $LASTEXITCODE
            Write-Error "CMake configuration ($($t.Name)) failed with exit code $configureExitCode." -ErrorAction Continue
            exit $configureExitCode
        }
    }

    Write-QiQiStep "Building $($t.Name) ($Config)"
    & cmake --build $t.BuildDir --config $Config
    if ($LASTEXITCODE -ne 0) {
        $buildExitCode = $LASTEXITCODE
        Write-Error "CMake build ($($t.Name), $Config) failed with exit code $buildExitCode." -ErrorAction Continue
        exit $buildExitCode
    }
}

# The x64 Broker cross-architecture test uses the x86 build from this run.
foreach ($t in $targets) {
    if ($SkipTests) {
        Write-QiQiWarn "Skipping CTest for $($t.Name) ($Config) because -SkipTests was requested."
    } else {
        Write-QiQiStep "Testing $($t.Name) ($Config)"
        $testArguments = @("--test-dir", $t.BuildDir, "-C", $Config, "--output-on-failure")
        if (-not [string]::IsNullOrWhiteSpace($TestRegex)) {
            $testArguments += @("-R", $TestRegex)
        }
        & ctest @testArguments
        if ($LASTEXITCODE -ne 0) {
            $testExitCode = $LASTEXITCODE
            Write-Error "CTest ($($t.Name), $Config) failed with exit code $testExitCode." -ErrorAction Continue
            exit $testExitCode
        }
    }
}

if ($SkipTests) {
    Write-QiQiWarn "Both x64 and x86 ($Config) builds succeeded; CTest was intentionally skipped."
} elseif (-not [string]::IsNullOrWhiteSpace($TestRegex)) {
    Write-Host "`nBoth x64 and x86 ($Config) builds and selected tests succeeded ($TestRegex)!" -ForegroundColor Green
} else {
    Write-Host "`nBoth x64 and x86 ($Config) builds and unit tests succeeded!" -ForegroundColor Green
}

if ($Package) {
    & (Join-Path $PSScriptRoot "build_wubi_glyph_pack.ps1") -BuildDirectory $targets[0].BuildDir -Config $Config

    Write-QiQiStep "Packaging Standalone Release Bundle (dist/)"
    $version = Get-QiQiVersion
    $dlls = Resolve-QiQiDllPaths -Config $Config
    $distRoot = Join-Path $QiQiRepoRoot "dist"
    $pkgName = "QiQiIME-v$version-win-x64-x86"
    $pkgDir = Join-Path $distRoot $pkgName
    $zipPath = Join-Path $distRoot "$pkgName.zip"

    if (Test-Path $pkgDir) { Remove-Item -Recurse -Force $pkgDir }
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }

    New-Item -ItemType Directory -Path (Join-Path $pkgDir "x64") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $pkgDir "x86") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $pkgDir "data") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $pkgDir "scripts") -Force | Out-Null

    Copy-Item $dlls.X64 -Destination (Join-Path $pkgDir "x64\qiqiime.dll")
    Copy-Item $dlls.X86 -Destination (Join-Path $pkgDir "x86\qiqiime.dll")
    foreach ($archPair in @(
        @{ Dir = (Split-Path -Parent $dlls.X64); Dest = (Join-Path $pkgDir "x64") },
        @{ Dir = (Split-Path -Parent $dlls.X86); Dest = (Join-Path $pkgDir "x86") }
    )) {
        foreach ($binaryName in (
            $QiQiToolExeNames +
            $QiQiConfigBrokerBinaryNames +
            @("QiQiIMEInstallerActions.dll"))) {
            $binaryPath = Join-Path $archPair.Dir $binaryName
            if (-not (Test-Path $binaryPath)) {
                throw "Missing tool or installer binary for packaging: $binaryPath"
            }
            Copy-Item $binaryPath -Destination (Join-Path $archPair.Dest $binaryName)
        }
    }

    foreach ($fileName in $QiQiDictionaryFileNames) {
        $srcFile = Join-Path $QiQiRepoRoot "data\$fileName"
        Copy-Item $srcFile -Destination (Join-Path $pkgDir "data")
    }
    $packs = @($targets | ForEach-Object { Join-Path $_.BuildDir "data\$QiQiRuntimeDataPack" })
    $packHashes = @($packs | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash } | Sort-Object -Unique)
    if ($packHashes.Count -ne 1) { throw "The x64 and x86 runtime data packs differ." }
    Copy-Item -LiteralPath $packs[0] -Destination (Join-Path $pkgDir "data")
    $glyphData = Join-Path $targets[0].BuildDir "data"
    Copy-Item -LiteralPath (Join-Path $glyphData "wubiglyphs.dat") -Destination (Join-Path $pkgDir "data")

    Copy-Item (Join-Path $PSScriptRoot "common.ps1") -Destination (Join-Path $pkgDir "scripts\common.ps1")
    Copy-Item (Join-Path $PSScriptRoot "register_ime.ps1") -Destination (Join-Path $pkgDir "scripts\register_ime.ps1")
    Copy-Item (Join-Path $PSScriptRoot "unregister_ime.ps1") -Destination (Join-Path $pkgDir "scripts\unregister_ime.ps1")
    Copy-Item (Join-Path $PSScriptRoot "repair_appcontainer_access.ps1") -Destination (Join-Path $pkgDir "scripts\repair_appcontainer_access.ps1")
    Copy-QiQiReleaseDocumentation -Destination $pkgDir
    Copy-Item -LiteralPath (Join-Path $glyphData "hanzi-writer\ARPHICPL.TXT") -Destination (Join-Path $pkgDir "licenses")

    Compress-Archive -Path $pkgDir -DestinationPath $zipPath -Force
    $zipSizeKB = [math]::Round((Get-Item $zipPath).Length / 1KB, 1)
    Write-QiQiPass "Release ZIP archive created: $zipPath ($zipSizeKB KB)"

    $symbolsDir = Join-Path $distRoot "$pkgName-symbols"
    $symbolsZip = Join-Path $distRoot "$pkgName-symbols.zip"
    Copy-QiQiSymbols -Dlls $dlls -Destination $symbolsDir
    Compress-Archive -Path (Join-Path $symbolsDir "x64"), (Join-Path $symbolsDir "x86") -DestinationPath $symbolsZip -Force
    Write-QiQiPass "Release PDB archive created: $symbolsZip"

    # Build Windows Installer (.msi) package if WiX Toolset CLI is available
    $wixCmd = Get-Command wix -ErrorAction SilentlyContinue
    $wixExe = if ($wixCmd) {
        $wixCmd.Source
    } elseif (Test-Path "$env:USERPROFILE\.dotnet\tools\wix.exe") {
        "$env:USERPROFILE\.dotnet\tools\wix.exe"
    } else {
        $null
    }

    if ($wixExe) {
        # Ensure WiX v7+ EULA is accepted if running WiX 7+
        & $wixExe eula accept wix7 2>$null | Out-Null
        $global:LASTEXITCODE = 0

        Build-QiQiMsiPackages -WixExe $wixExe -StageDir $pkgDir -Destination $distRoot -Version $version
        & (Join-Path $QiQiRepoRoot "tests\installer\packages.ps1") -PackageDirectory $distRoot -Version $version
    } else {
        Write-QiQiWarn "WiX Toolset CLI not found (install via 'dotnet tool install --global wix' to build .msi)"
    }
}
