# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [Parameter(Mandatory = $true)][string]$SourceDirectory,
    [Parameter(Mandatory = $true)][string]$OutputPath
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

# QQDP v1 section IDs, in RuntimeDataSection order.
$names = @('full.idx', 'pinyin.idx', 'conv.idx', 'charset.idx', 'emoji.tsv', 'symbols.tsv', 'wubisplit.tsv')
[long]$offset = (3 + 3 * $names.Count) * 4
$sections = @(
    foreach ($name in $names) {
        $source = Get-Item -LiteralPath (Join-Path $SourceDirectory $name)
        $offset = ($offset + 7) -band -8
        if ($source.PSIsContainer -or $source.Length -le 0 -or $source.Length -gt (128MB - $offset)) {
            throw "Invalid size for runtime data section: $name"
        }
        $bytes = [IO.File]::ReadAllBytes($source.FullName)
        if ($bytes.LongLength -ne $source.Length) { throw "Runtime data changed while reading: $name" }
        @{ Offset = $offset; Bytes = $bytes }
        $offset += $bytes.LongLength
    }
)

$output = [IO.Path]::GetFullPath($OutputPath)
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($output))
$temporary = "$output.$([guid]::NewGuid().ToString('N')).tmp"
try {
    $file = [IO.File]::Open($temporary, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try {
        $writer = [IO.BinaryWriter]::new($file)
        try {
            $writer.Write([uint32]0x50445151)
            $writer.Write([uint32]1)
            $writer.Write([uint32]$sections.Count)
            for ($i = 0; $i -lt $sections.Count; ++$i) {
                $writer.Write([uint32]$i)
                $writer.Write([uint32]$sections[$i].Offset)
                $writer.Write([uint32]$sections[$i].Bytes.Length)
            }
            foreach ($section in $sections) {
                $writer.Write([byte[]]::new([int]($section.Offset - $file.Position)))
                $writer.Write([byte[]]$section.Bytes)
            }
        } finally {
            $writer.Dispose()
        }
    } finally {
        $file.Dispose()
    }
    Move-Item -LiteralPath $temporary -Destination $output -Force
} finally {
    if (Test-Path -LiteralPath $temporary -PathType Leaf) {
        Remove-Item -LiteralPath $temporary
    }
}
