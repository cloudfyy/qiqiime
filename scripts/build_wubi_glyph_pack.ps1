# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [Parameter(Mandatory = $true)]
    [string]$BuildDirectory,
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release"
)

. (Join-Path $PSScriptRoot "common.ps1")

function Assert-QiQiArphicLicense([string]$Path) {
    $expected = "5590533436C70F10F2F524EE61456238C290175C6662FBE1C700B5F038A6D328"
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $expected) {
        throw "The Arphic Public License at $Path does not match the pinned upstream license."
    }
}

$BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path
Write-QiQiStep "Building the Wubi glyph pack exporter"
& cmake --build $BuildDirectory --config $Config --target qiqi_wubi_glyph_pack
if ($LASTEXITCODE -ne 0) { throw "Wubi glyph pack exporter build failed (exit $LASTEXITCODE)." }

$exporter = Join-Path $BuildDirectory "$Config\qiqi_wubi_glyph_pack.exe"
$revision = & $exporter --outline-revision
if ($LASTEXITCODE -ne 0 -or $revision -isnot [string] -or $revision -cnotmatch '\A[0-9a-f]{40}\z') {
    throw "Could not read the pinned Hanzi Writer Data revision (exit $LASTEXITCODE)."
}

$dataDirectory = Join-Path $BuildDirectory "data"
$outlines = Join-Path $dataDirectory "hanzi-writer"
if (-not (Test-Path -LiteralPath $outlines)) {
    Write-QiQiStep "Preparing Hanzi Writer Data ($revision)"
    $temporary = Join-Path $dataDirectory ("hanzi-writer-download-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $temporary | Out-Null
    try {
        $archive = Join-Path $temporary "hanzi-writer.zip"
        Invoke-WebRequest -UseBasicParsing -TimeoutSec 120 `
            -Uri "https://codeload.github.com/chanind/hanzi-writer-data/zip/$revision" -OutFile $archive
        Expand-Archive -LiteralPath $archive -DestinationPath $temporary
        $source = Join-Path $temporary "hanzi-writer-data-$revision"
        $sourceLicense = Join-Path $source "ARPHICPL.TXT"
        Assert-QiQiArphicLicense $sourceLicense
        $sourceData = Join-Path $source "data"
        if (-not (Test-Path -LiteralPath $sourceData -PathType Container)) {
            throw "The pinned Hanzi Writer Data archive is missing its data directory."
        }
        Copy-Item -LiteralPath $sourceLicense -Destination $sourceData
        [IO.Directory]::Move($sourceData, $outlines)
    } finally {
        Remove-Item -LiteralPath $temporary -Recurse -Force
    }
}

Assert-QiQiArphicLicense (Join-Path $outlines "ARPHICPL.TXT")
$draft = Join-Path $QiQiRepoRoot "data\wubi-stroke-draft.json"
$pack = Join-Path $dataDirectory "wubiglyphs.dat"
Write-QiQiStep "Exporting Wubi glyphs against the packaged decomposition table"
& $exporter --bundled-table $outlines $draft $pack
if ($LASTEXITCODE -ne 0) { throw "Wubi glyph pack export failed (exit $LASTEXITCODE)." }
Write-QiQiPass "Wubi glyph pack created: $pack"
