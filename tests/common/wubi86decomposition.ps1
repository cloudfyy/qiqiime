# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

Add-Type -AssemblyName System.IO.Compression.FileSystem
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$generator = Join-Path $repoRoot 'scripts\generate_wubi86_decomposition.ps1'
& $generator -Check

$directory = Join-Path ([IO.Path]::GetTempPath()) ('QiQiWubi86Decomposition-' + [guid]::NewGuid().ToString('N'))
$workbook = Join-Path $directory 'review.xlsx'
$dictionary = Join-Path $directory 'dictionary.txt'
$output = Join-Path $directory 'output.tsv'
$utf8 = [Text.UTF8Encoding]::new($false, $true)

function New-ReviewWorkbook([string[]]$Rows) {
    # Use a reordered header at B3 on the second sheet to exercise named-table lookup.
    $header = "复核状态`t字符`t规则`t字根序`t取根位置`t末笔`t字型`t识别键`t笔画键序`t全码`t简码`t提示"
    $namespace = 'http://schemas.openxmlformats.org/spreadsheetml/2006/main'
    $office = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships'
    $package = 'http://schemas.openxmlformats.org/package/2006/relationships'
    $lines = @($header) + $Rows
    $sheetRows = @(
        for ($i = 0; $i -lt $lines.Count; $i++) {
            $number = $i + 3
            $values = $lines[$i].Split([char]9)
            $cells = @(
                for ($j = 0; $j -lt $values.Count; $j++) {
                    $column = [char]([int][char]'B' + $j)
                    $value = [Security.SecurityElement]::Escape($values[$j])
                    "<c r=`"$column$number`" t=`"inlineStr`"><is><t>$value</t></is></c>"
                }
            ) -join ''
            "<row r=`"$number`">$cells</row>"
        }
    ) -join ''
    $columnId = 0
    $columns = @(
        foreach ($name in $header.Split([char]9)) {
            $columnId++
            "<tableColumn id=`"$columnId`" name=`"$name`"/>"
        }
    ) -join ''
    $parts = @{
        'xl/workbook.xml' = "<workbook xmlns=`"$namespace`" xmlns:r=`"$office`"><sheets><sheet name=`"Notes`" sheetId=`"1`" r:id=`"rId1`"/><sheet name=`"Review`" sheetId=`"2`" r:id=`"rId2`"/></sheets></workbook>"
        'xl/_rels/workbook.xml.rels' = "<Relationships xmlns=`"$package`"><Relationship Id=`"rId1`" Type=`"$office/worksheet`" Target=`"worksheets/sheet1.xml`"/><Relationship Id=`"rId2`" Type=`"$office/worksheet`" Target=`"/xl/worksheets/sheet2.xml`"/></Relationships>"
        'xl/worksheets/sheet1.xml' = "<worksheet xmlns=`"$namespace`"><sheetData/></worksheet>"
        'xl/worksheets/sheet2.xml' = "<worksheet xmlns=`"$namespace`" xmlns:r=`"$office`"><sheetData>$sheetRows</sheetData><tableParts count=`"1`"><tablePart r:id=`"rId1`"/></tableParts></worksheet>"
        'xl/worksheets/_rels/sheet2.xml.rels' = "<Relationships xmlns=`"$package`"><Relationship Id=`"rId1`" Type=`"$office/table`" Target=`"../tables/table1.xml`"/></Relationships>"
        'xl/tables/table1.xml' = "<table xmlns=`"$namespace`" id=`"1`" name=`"wubi86_split_pilot`" displayName=`"wubi86_split_pilot`" ref=`"B3:M$($lines.Count + 2)`" totalsRowShown=`"0`"><tableColumns count=`"12`">$columns</tableColumns></table>"
    }
    [IO.File]::Delete($workbook)
    $archive = [IO.Compression.ZipFile]::Open($workbook, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($part in $parts.GetEnumerator()) {
            $stream = $archive.CreateEntry($part.Key).Open()
            try {
                $bytes = $utf8.GetBytes($part.Value)
                $stream.Write($bytes, 0, $bytes.Length)
            } finally {
                $stream.Dispose()
            }
        }
    } finally {
        $archive.Dispose()
    }
}

function Confirm-ImportRejected([string]$ExpectedError, [string]$PriorOutput, [switch]$Check) {
    $rejected = $false
    try {
        & $generator -WorkbookPath $workbook -DictionaryPath $dictionary -OutputPath $output -Check:$Check
    } catch {
        if ($_.Exception.Message -notlike $ExpectedError) { throw }
        $rejected = $true
    }
    if (!$rejected) { throw "Expected import to fail with $ExpectedError." }
    if (![string]::Equals($utf8.GetString([IO.File]::ReadAllBytes($output)), $PriorOutput, [StringComparison]::Ordinal)) {
        throw 'A rejected import replaced the previous output.'
    }
}

[void][IO.Directory]::CreateDirectory($directory)
try {
    $has = "正确`t有`t末笔识别`t𠂇:d|月:E`t1,2`t横`t上下`tF`t-`tDEF`te`t补识别码 F"
    $vessel = "正确`t器`t首三末`t口:K|口:K|犬:D|口:K|口:K`t1,2,3,5`t-`t-`t-`t-`tKKDK`t-`t跳过第 4 根"
    $pending = "待人工复核`t明"
    $rows = @($has, $vessel, $pending)
    $codes = "e 有 月`ndef 有`nkkdk 嚣 器`n"
    [IO.File]::WriteAllText($dictionary, $codes, $utf8)
    New-ReviewWorkbook $rows
    & $generator -WorkbookPath $workbook -DictionaryPath $dictionary -OutputPath $output
    & $generator -WorkbookPath $workbook -DictionaryPath $dictionary -OutputPath $output -Check
    $saved = $utf8.GetString([IO.File]::ReadAllBytes($output))
    $expected = "器`t首三末`t口:K|口:K|犬:D|口:K|口:K`t1,2,3,5`t-`t-`t-`t-`tKKDK`t-`t跳过第 4 根`n" +
        "有`t末笔识别`t𠂇:D|月:E`t1,2`t横`t上下`tF`t-`tDEF`tE`t补识别码 F`n"
    $generatedRows = @($saved.Split("`n") | Select-Object -Skip 3) -join "`n"
    if ($generatedRows -cne $expected) { throw 'Expected exactly the reviewed rows, in Unicode order, with normalized keys.' }

    $withBom = [char]0xFEFF + $saved
    [IO.File]::WriteAllText($output, $withBom, $utf8)
    Confirm-ImportRejected '*decomposition table is missing or out of date*' $withBom -Check
    & $generator -WorkbookPath $workbook -DictionaryPath $dictionary -OutputPath $output
    if (![string]::Equals($utf8.GetString([IO.File]::ReadAllBytes($output)), $saved, [StringComparison]::Ordinal)) {
        throw 'Regenerating an existing output did not reproduce the original UTF-8 file.'
    }

    New-ReviewWorkbook @($has, $vessel.Replace('1,2,3,5', '1,2,3,4'), $pending)
    Confirm-ImportRejected "*row 5, column '取根位置': expected 1,2,3,5*" $saved

    New-ReviewWorkbook ($rows + $has)
    Confirm-ImportRejected "*row 7, column '字符': duplicate reviewed character*" $saved

    New-ReviewWorkbook $rows
    [IO.File]::WriteAllText($dictionary, $codes.Replace('kkdk 嚣 器', 'kkdk 嚣'), $utf8)
    Confirm-ImportRejected "*row 5, column '全码': '器' is not listed under KKDK*" $saved
    Write-Output 'Passed named-table import, exact code membership, reproducible output, and rejection without data loss.'
} finally {
    foreach ($file in $workbook, $dictionary, $output) { [IO.File]::Delete($file) }
    [IO.Directory]::Delete($directory)
}
