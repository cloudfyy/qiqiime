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
$haifeng = Join-Path $directory 'haifeng.txt'
$output = Join-Path $directory 'output.tsv'
$utf8 = [Text.UTF8Encoding]::new($false, $true)

function New-ReviewWorkbook([string[]]$Rows) {
    # Use a reordered header at B3 on the second sheet to exercise named-table lookup.
    $header = "复核状态`t字符`t规则`t字根序`t取根位置`t末笔`t字型`t识别键`t笔画键序`t全码`t简码`t提示`t全码核验码表"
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
        'xl/tables/table1.xml' = "<table xmlns=`"$namespace`" id=`"1`" name=`"wubi86_split_pilot`" displayName=`"wubi86_split_pilot`" ref=`"B3:N$($lines.Count + 2)`" totalsRowShown=`"0`"><tableColumns count=`"13`">$columns</tableColumns></table>"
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
        & $generator -WorkbookPath $workbook -DictionaryPath $dictionary -HaifengDictionaryPath $haifeng -OutputPath $output -Check:$Check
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
    $selected = "鼎`t首三末（仅展示取码字根）`t目:H|左下竖折:N|丆:D|末横折:N`t1,2,3,末`t-`t-`t-`t-`tHNDN`t-`t中间略"
    $form = "式`t末笔识别`t弋:A|工:A`t1,2`t横`t杂合`tD`t-`tAAD`tAA`t极点收录 AA"
    $suffix = "靥`t首三末（定义后缀 L）`t厂:D|犬:D|丆:D|冂:M|两竖:J|三:D`t1,2,3,6`t-`t-`t-`t-`tDDDL`t-`t末键按码表取 L"
    $pending = "待人工复核`t明"
    $rows = @($has, $vessel, "正确`t$selected", "正确`t$form`t海峰", "正确`t$suffix", $pending)
    $codes = "e 有 月`ndef 有`nkkdk 嚣 器`nhndn 鼎`naa 式`ndddl 靥`n"
    [IO.File]::WriteAllText($dictionary, $codes, $utf8)
    [IO.File]::WriteAllText($haifeng, "aad 式`n", $utf8)
    New-ReviewWorkbook $rows
    $options = @{ WorkbookPath = $workbook; DictionaryPath = $dictionary; HaifengDictionaryPath = $haifeng; OutputPath = $output }
    & $generator @options
    & $generator @options -Check
    $saved = $utf8.GetString([IO.File]::ReadAllBytes($output))
    $expected = "器`t首三末`t口:K|口:K|犬:D|口:K|口:K`t1,2,3,5`t-`t-`t-`t-`tKKDK`t-`t跳过第 4 根`n" +
        "$form`n有`t末笔识别`t𠂇:D|月:E`t1,2`t横`t上下`tF`t-`tDEF`tE`t补识别码 F`n$suffix`n$selected`n"
    $generatedRows = @($saved.Split("`n") | Select-Object -Skip 3) -join "`n"
    if ($generatedRows -cne $expected) { throw 'Expected exactly the reviewed rows, in Unicode order, with normalized keys.' }

    $withBom = [char]0xFEFF + $saved
    [IO.File]::WriteAllText($output, $withBom, $utf8)
    Confirm-ImportRejected '*decomposition table is missing or out of date*' $withBom -Check
    & $generator @options
    if (![string]::Equals($utf8.GetString([IO.File]::ReadAllBytes($output)), $saved, [StringComparison]::Ordinal)) {
        throw 'Regenerating an existing output did not reproduce the original UTF-8 file.'
    }

    New-ReviewWorkbook @($has, $vessel.Replace('1,2,3,5', '1,2,3,4'), $pending)
    Confirm-ImportRejected "*row 5, column '取根位置': expected 1,2,3,5*" $saved

    New-ReviewWorkbook ($rows + $has)
    Confirm-ImportRejected "*row 10, column '字符': duplicate reviewed character*" $saved

    New-ReviewWorkbook @("正确`t" + $selected.Replace('1,2,3,末', '1,2,3,4'))
    Confirm-ImportRejected "*row 4, column '取根位置': expected 1,2,3,末*" $saved

    New-ReviewWorkbook @("正确`t" + $suffix.Replace('DDDL', 'ADDL'))
    Confirm-ImportRejected "*row 4, column '全码': the rule yields DDDL*" $saved

    New-ReviewWorkbook @("正确`t$form")
    Confirm-ImportRejected "*row 4, column '全码': '式' is not listed under AAD in the Jidian code table*" $saved

    New-ReviewWorkbook $rows
    [IO.File]::WriteAllText($dictionary, $codes.Replace('kkdk 嚣 器', 'kkdk 嚣'), $utf8)
    Confirm-ImportRejected "*row 5, column '全码': '器' is not listed under KKDK*" $saved
    Write-Output 'Passed named-table import, exact code membership, reproducible output, and rejection without data loss.'
} finally {
    foreach ($file in $workbook, $dictionary, $haifeng, $output) { [IO.File]::Delete($file) }
    [IO.Directory]::Delete($directory)
}
