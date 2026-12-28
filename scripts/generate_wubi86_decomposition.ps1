# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

[CmdletBinding()]
param(
    [string]$WorkbookPath = (Join-Path $PSScriptRoot '..\data\wubi86-decomposition.xlsx'),
    [string]$DictionaryPath = (Join-Path $PSScriptRoot '..\data\wubi86_jidian.txt'),
    [string]$OutputPath = (Join-Path $PSScriptRoot '..\data\wubisplit.tsv'),
    [switch]$Check,
    [string]$HaifengDictionaryPath = (Join-Path $PSScriptRoot '..\data\wubi86_haifeng.txt')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

Add-Type -AssemblyName System.IO.Compression.FileSystem
$sheetNamespace = 'http://schemas.openxmlformats.org/spreadsheetml/2006/main'
$relationshipNamespace = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships'
$packageNamespace = 'http://schemas.openxmlformats.org/package/2006/relationships'
$tableName = 'wubi86_split_pilot'
$fields = @('字符', '规则', '字根序', '取根位置', '末笔', '字型', '识别键', '笔画键序', '全码', '简码', '提示')
$reviewField = '复核状态'
$codeTableField = '全码核验码表'
$selectedRootsRule = '首三末（仅展示取码字根）'
$definedSuffixRule = '首三末（定义后缀 L）'
$utf8 = [Text.UTF8Encoding]::new($false, $true)

function Read-WorkbookPart([IO.Compression.ZipArchive]$Archive, [string]$Part) {
    $entry = $Archive.GetEntry($Part)
    if ($null -eq $entry) { throw "Missing XLSX part: $Part." }
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Prohibit
    $settings.XmlResolver = $null
    $stream = $entry.Open()
    try {
        $reader = [Xml.XmlReader]::Create($stream, $settings)
        try {
            $document = [Xml.XmlDocument]::new()
            $document.Load($reader)
            return ,$document
        } finally {
            $reader.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

function Get-WorkbookTargets([IO.Compression.ZipArchive]$Archive, [string]$Part) {
    $slash = $Part.LastIndexOf('/')
    $relationships = $Part.Substring(0, $slash + 1) + '_rels/' + $Part.Substring($slash + 1) + '.rels'
    $document = Read-WorkbookPart $Archive $relationships
    $targets = @{}
    $base = [Uri]"https://xlsx.invalid/$Part"
    foreach ($relation in $document.GetElementsByTagName('Relationship', $packageNamespace)) {
        if ($relation.GetAttribute('TargetMode') -ceq 'External') { continue }
        # URI resolution is only for ZIP entry names; no external resource is opened.
        $uri = [Uri]::new($base, $relation.GetAttribute('Target'))
        if ($uri.GetLeftPart([UriPartial]::Authority) -cne 'https://xlsx.invalid' -or $uri.Query -or $uri.Fragment) {
            throw "Invalid internal relationship in $relationships."
        }
        $targets.Add($relation.GetAttribute('Id'), @{
            Part = [Uri]::UnescapeDataString($uri.AbsolutePath.TrimStart('/'))
            Type = $relation.GetAttribute('Type')
        })
    }
    return $targets
}

function Find-DecompositionTable([IO.Compression.ZipArchive]$Archive) {
    $workbookPart = 'xl/workbook.xml'
    $workbook = Read-WorkbookPart $Archive $workbookPart
    $targets = Get-WorkbookTargets $Archive $workbookPart
    $found = $null
    foreach ($sheet in $workbook.GetElementsByTagName('sheet', $sheetNamespace)) {
        $target = $targets[$sheet.GetAttribute('id', $relationshipNamespace)]
        if ($null -eq $target) { throw 'A workbook sheet is missing an internal relationship.' }
        if ($target.Type -cne "$relationshipNamespace/worksheet") { continue }
        $worksheet = Read-WorkbookPart $Archive $target.Part
        $parts = $worksheet.GetElementsByTagName('tablePart', $sheetNamespace)
        if ($parts.Count -eq 0) { continue }
        $sheetTargets = Get-WorkbookTargets $Archive $target.Part
        foreach ($part in $parts) {
            $related = $sheetTargets[$part.GetAttribute('id', $relationshipNamespace)]
            if ($null -eq $related -or $related.Type -cne "$relationshipNamespace/table") {
                throw "Invalid table relationship in worksheet '$($sheet.GetAttribute('name'))'."
            }
            $table = (Read-WorkbookPart $Archive $related.Part).DocumentElement
            if ($table.GetAttribute('name') -cne $tableName) { continue }
            if ($null -ne $found) { throw "Duplicate Excel table '$tableName'." }
            $found = @{ Sheet = $worksheet; Table = $table; Name = $sheet.GetAttribute('name') }
        }
    }
    if ($null -eq $found) { throw "Missing Excel table '$tableName'." }
    return $found
}

function Read-SpreadsheetText([Xml.XmlElement]$Element) {
    return (@(
        foreach ($child in $Element.ChildNodes) {
            if ($child.LocalName -ceq 't') {
                $child.InnerText
            } elseif ($child.LocalName -ceq 'r') {
                $child.GetElementsByTagName('t', $sheetNamespace).Item(0).InnerText
            }
        }
    ) -join '')
}

function Read-WorkbookCell([Xml.XmlElement]$Cell, [string[]]$SharedStrings, [string]$Location) {
    if ($null -eq $Cell) { return '' }
    if ($Cell.GetElementsByTagName('f', $sheetNamespace).Count -ne 0) {
        throw "${Location}: formulas are not accepted; enter text."
    }
    $value = $Cell.GetElementsByTagName('v', $sheetNamespace).Item(0)
    $type = $Cell.GetAttribute('t')
    if ($type -ceq 'inlineStr') {
        $inline = $Cell.GetElementsByTagName('is', $sheetNamespace).Item(0)
        return Read-SpreadsheetText $inline
    }
    if ($null -eq $value -or $value.InnerText -ceq '') { return '' }
    if ($type -ceq 's') {
        $index = 0
        if (![int]::TryParse($value.InnerText, [ref]$index) -or $index -lt 0 -or $index -ge $SharedStrings.Length) {
            throw "${Location}: invalid shared string index."
        }
        return $SharedStrings[$index]
    }
    if ($type -ceq 'str') { return $value.InnerText }
    throw "${Location}: expected a text cell; check for automatic Excel conversions."
}

function Get-ExcelColumn([string]$Letters) {
    $column = 0
    foreach ($letter in $Letters.ToCharArray()) {
        $column = $column * 26 + [int]$letter - [int][char]'A' + 1
    }
    return $column
}

function Convert-ReviewedSplit([hashtable]$Values, [string]$Location) {
    foreach ($field in $fields) {
        if ($Values[$field] -match '[\x00-\x1F\x7F]') {
            throw "$Location, column '${field}': control characters are not accepted."
        }
        $Values[$field] = $Values[$field].Trim()
    }
    foreach ($field in '取根位置', '末笔', '字型', '识别键', '笔画键序', '简码') {
        if (!$Values[$field]) { $Values[$field] = '-' }
    }
    foreach ($field in '识别键', '笔画键序', '全码', '简码') {
        $Values[$field] = $Values[$field].ToUpperInvariant()
    }
    $character = $Values['字符']
    if ($character.Length -ne 1 -and ($character.Length -ne 2 -or ![char]::IsSurrogatePair($character, 0))) {
        throw "$Location, column '字符': expected one Unicode character."
    }
    $scalar = [char]::ConvertToUtf32($character, 0)
    if ($Values['全码'] -cnotmatch '^[A-Y]{1,4}$') {
        throw "$Location, column '全码': expected one to four keys from A to Y."
    }
    $shortCode = $Values['简码']
    if ($shortCode -cne '-' -and ($shortCode -cnotmatch '^[A-Y]{1,3}$' -or $shortCode.Length -ge $Values['全码'].Length)) {
        throw "$Location, column '简码': expected a code shorter than the full code."
    }
    if (!$Values['提示']) { throw "$Location, column '提示': expected a reviewed explanation." }

    $roots = $Values['字根序'].Split('|')
    $keys = @(
        foreach ($root in $roots) {
            if ($root -cnotmatch '^([^|:]+):([A-Ya-y])$' -or [string]::IsNullOrWhiteSpace($Matches[1])) {
                throw "$Location, column '字根序': expected an ordered list such as 日:J|月:E."
            }
            $Matches[2].ToUpperInvariant()
        }
    )
    $rule = $Values['规则']
    $positions = '-'
    $derived = switch -CaseSensitive ($rule) {
        '末笔识别' {
            if ($keys.Count -notin 2, 3) { throw "$Location, column '字根序': this rule needs two or three roots." }
            $strokes = @{ '横' = 'GFD'; '竖' = 'HJK'; '撇' = 'TRE'; '点捺' = 'YUI'; '折' = 'NBV' }
            $shapes = @{ '左右' = 0; '上下' = 1; '杂合' = 2 }
            if (!$strokes.ContainsKey($Values['末笔'])) { throw "$Location, column '末笔': unknown stroke." }
            if (!$shapes.ContainsKey($Values['字型'])) { throw "$Location, column '字型': unknown structure." }
            $key = $strokes[$Values['末笔']].Substring($shapes[$Values['字型']], 1)
            if ($key -cne $Values['识别键']) { throw "$Location, column '识别键': expected $key." }
            $positions = (1..$keys.Count) -join ','
            ($keys -join '') + $key
        }
        { $_ -cin '四根全取', $selectedRootsRule } {
            if ($keys.Count -ne 4) { throw "$Location, column '字根序': this rule needs four roots." }
            $positions = if ($rule -ceq $selectedRootsRule) { '1,2,3,末' } else { '1,2,3,4' }
            $keys -join ''
        }
        { $_ -cin '首三末', $definedSuffixRule } {
            if ($keys.Count -le 4) { throw "$Location, column '字根序': this rule needs more than four roots." }
            $positions = "1,2,3,$($keys.Count)"
            $last = $keys[-1]
            if ($rule -ceq $definedSuffixRule) {
                if ($last -ceq 'L') { throw "$Location, column '规则': the last root already yields L." }
                $last = 'L'
            }
            ($keys[0, 1, 2] -join '') + $last
        }
        { $_ -cin '键名字', '成字字根', '单笔画' } {
            if ($keys.Count -ne 1 -or $roots[0].Split(':')[0] -cne $character) {
                throw "$Location, column '字根序': expected the character itself as the single root."
            }
            if ($rule -ceq '键名字') {
                $keys[0] * 4
            } elseif ($rule -ceq '成字字根') {
                if ($Values['笔画键序'] -cnotmatch '^[GHTYN]{2,3}$') {
                    throw "$Location, column '笔画键序': expected two or three stroke keys."
                }
                $keys[0] + $Values['笔画键序']
            } else {
                if ($keys[0] -cnotmatch '^[GHTYN]$') { throw "$Location, column '字根序': invalid stroke key." }
                ($keys[0] * 2) + 'LL'
            }
        }
        default { throw "$Location, column '规则': unknown split rule." }
    }
    if ($Values['取根位置'] -cne $positions) {
        throw "$Location, column '取根位置': expected $positions for '$rule'."
    }
    if ($rule -cne '末笔识别') {
        foreach ($field in '末笔', '字型', '识别键') {
            if ($Values[$field] -cne '-') { throw "$Location, column '${field}': not applicable to '$rule'." }
        }
    }
    if ($rule -cne '成字字根' -and $Values['笔画键序'] -cne '-') {
        throw "$Location, column '笔画键序': not applicable to '$rule'."
    }
    if ($Values['全码'] -cne $derived) { throw "$Location, column '全码': the rule yields $derived." }
    $Values['字根序'] = (@(
        for ($i = 0; $i -lt $roots.Count; $i++) { $roots[$i].Split(':')[0] + ':' + $keys[$i] }
    ) -join '|')
    return @{ Scalar = $scalar; Values = $Values; Location = $Location }
}

function Read-CodePairs([string]$Path, [Collections.Generic.HashSet[string]]$RequiredCodes) {
    $pairs = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($line in [IO.File]::ReadLines($Path, $utf8)) {
        if ($line -cnotmatch '^([a-y]{1,4})[ \t]+(.+)$') { continue }
        $code = $Matches[1].ToUpperInvariant()
        if (!$RequiredCodes.Contains($code)) { continue }
        foreach ($word in ($Matches[2] -split '[ \t]+')) { $null = $pairs.Add("$code`t$word") }
    }
    return ,$pairs
}

$workbook = (Resolve-Path -LiteralPath $WorkbookPath).ProviderPath
$dictionary = (Resolve-Path -LiteralPath $DictionaryPath).ProviderPath
$haifengDictionary = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($HaifengDictionaryPath)
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
if ($output -in $workbook, $dictionary, $haifengDictionary) {
    throw 'The output must be separate from the workbook and code tables.'
}

$records = [Collections.Generic.SortedDictionary[int, object]]::new()
$requiredCodes = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$requiredHaifengCodes = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$skipped = 0
$archive = [IO.Compression.ZipFile]::OpenRead($workbook)
try {
    $source = Find-DecompositionTable $archive
    $range = $source.Table.GetAttribute('ref')
    if ($range -cnotmatch '^([A-Z]{1,3})([1-9][0-9]{0,6}):([A-Z]{1,3})([1-9][0-9]{0,6})$') {
        throw "Invalid range for Excel table '$tableName'."
    }
    $firstColumn = Get-ExcelColumn $Matches[1]
    $headerRow = [int]$Matches[2]
    $lastColumn = Get-ExcelColumn $Matches[3]
    $lastRow = [int]$Matches[4]
    $tableColumns = $source.Table.GetElementsByTagName('tableColumn', $sheetNamespace)
    if ($lastColumn -gt 16384 -or $lastRow -gt 1048576 -or $lastRow -le $headerRow -or
        $lastColumn - $firstColumn + 1 -ne $tableColumns.Count -or
        $source.Table.GetAttribute('headerRowCount') -cnotin '', '1' -or
        $source.Table.GetAttribute('totalsRowCount') -cnotin '', '0' -or
        $source.Table.GetAttribute('totalsRowShown') -cin '1', 'true') {
        throw "Excel table '$tableName' must have one header row, data rows, and no totals row."
    }
    $columns = @{}
    for ($i = 0; $i -lt $tableColumns.Count; $i++) {
        $name = $tableColumns.Item($i).GetAttribute('name')
        if (!$name -or $columns.ContainsKey($name)) { throw "Duplicate or empty column in Excel table '$tableName'." }
        $columns.Add($name, $firstColumn + $i)
    }
    foreach ($name in $fields + $reviewField) {
        if (!$columns.ContainsKey($name)) { throw "Missing column '$name' in Excel table '$tableName'." }
    }
    $hasCodeTable = $columns.ContainsKey($codeTableField)
    $inputFields = $fields + $reviewField
    if ($hasCodeTable) { $inputFields += $codeTableField }
    [string[]]$strings = @(
        if ($null -ne $archive.GetEntry('xl/sharedStrings.xml')) {
            $shared = Read-WorkbookPart $archive 'xl/sharedStrings.xml'
            foreach ($entry in $shared.GetElementsByTagName('si', $sheetNamespace)) { Read-SpreadsheetText $entry }
        }
    )
    $headerChecked = $false
    foreach ($row in $source.Sheet.GetElementsByTagName('row', $sheetNamespace)) {
        $rowNumber = [int]$row.GetAttribute('r')
        if ($rowNumber -lt $headerRow -or $rowNumber -gt $lastRow) { continue }
        $location = "Worksheet '$($source.Name)', row $rowNumber"
        $cells = @{}
        foreach ($cell in $row.GetElementsByTagName('c', $sheetNamespace)) {
            if ($cell.GetAttribute('r') -cnotmatch '^([A-Z]{1,3})([1-9][0-9]{0,6})$' -or [int]$Matches[2] -ne $rowNumber) {
                throw "${location}: invalid cell reference."
            }
            $column = Get-ExcelColumn $Matches[1]
            if ($column -ge $firstColumn -and $column -le $lastColumn) { $cells.Add($column, $cell) }
        }
        if ($rowNumber -eq $headerRow) {
            foreach ($name in $inputFields) {
                if ((Read-WorkbookCell $cells[$columns[$name]] $strings "$location, column '$name'") -cne $name) {
                    throw "$location, column '${name}': the cell does not match the Excel table header."
                }
            }
            $headerChecked = $true
            continue
        }
        if (!$headerChecked) { throw "Missing header row for Excel table '$tableName'." }
        $status = (Read-WorkbookCell $cells[$columns[$reviewField]] $strings "$location, column '$reviewField'").Trim()
        if ($status -cne '正确') {
            if ($status -cnotin '', '待人工复核', '需修正', '存疑') {
                throw "$location, column '${reviewField}': unknown review status."
            }
            if ($cells.Count -gt 0) { $skipped++ }
            continue
        }
        $values = @{}
        foreach ($name in $fields) {
            $values.Add($name, (Read-WorkbookCell $cells[$columns[$name]] $strings "$location, column '$name'"))
        }
        $record = Convert-ReviewedSplit $values $location
        if ($records.ContainsKey($record.Scalar)) { throw "$location, column '字符': duplicate reviewed character." }
        $codeTable = if ($hasCodeTable) {
            (Read-WorkbookCell $cells[$columns[$codeTableField]] $strings "$location, column '$codeTableField'").Trim()
        } else { '' }
        if ($codeTable -cnotin '', '极点', '海峰') {
            throw "$location, column '${codeTableField}': expected 极点 or 海峰."
        }
        $record.FullCodeInHaifeng = $codeTable -ceq '海峰'
        $records.Add($record.Scalar, $record)
        if ($record.FullCodeInHaifeng) {
            $null = $requiredHaifengCodes.Add($values['全码'])
        } else {
            $null = $requiredCodes.Add($values['全码'])
        }
        if ($values['简码'] -cne '-') { $null = $requiredCodes.Add($values['简码']) }
    }
} finally {
    $archive.Dispose()
}
if ($records.Count -eq 0) { throw "No reviewed rows in Excel table '$tableName'." }

$jidianPairs = Read-CodePairs $dictionary $requiredCodes
$haifengPairs = $null
if ($requiredHaifengCodes.Count -gt 0) {
    $haifengPairs = Read-CodePairs $haifengDictionary $requiredHaifengCodes
}

$lines = [Collections.Generic.List[string]]::new()
$lines.Add('# QiQi Wubi 86 Decomposition 1')
$lines.Add("# Generated by scripts/generate_wubi86_decomposition.ps1; edit the Excel source.")
$lines.Add($fields -join "`t")
foreach ($record in $records.Values) {
    $values = $record.Values
    $character = $values['字符']
    foreach ($field in '全码', '简码') {
        $code = $values[$field]
        $pairs = $jidianPairs
        $table = 'Jidian'
        if ($field -ceq '全码' -and $record.FullCodeInHaifeng) {
            $pairs = $haifengPairs
            $table = 'Haifeng'
        }
        if ($code -cne '-' -and !$pairs.Contains("$code`t$character")) {
            throw "$($record.Location), column '${field}': '$character' is not listed under $code in the $table code table."
        }
    }
    $lines.Add(($fields | ForEach-Object { $values[$_] }) -join "`t")
}
$text = ($lines -join "`n") + "`n"

if ($Check) {
    if (![IO.File]::Exists($output) -or
        ![string]::Equals($utf8.GetString([IO.File]::ReadAllBytes($output)), $text, [StringComparison]::Ordinal)) {
        throw 'The generated decomposition table is missing or out of date. Run this script without -Check.'
    }
    Write-Output "Verified $($records.Count) reviewed Wubi 86 splits; skipped $skipped unapproved rows."
} else {
    $temporary = "$output.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        [IO.File]::WriteAllText($temporary, $text, $utf8)
        if ([IO.File]::Exists($output)) {
            [IO.File]::Replace($temporary, $output, [NullString]::Value)
        } else {
            [IO.File]::Move($temporary, $output)
        }
    } finally {
        if ([IO.File]::Exists($temporary)) { [IO.File]::Delete($temporary) }
    }
    Write-Output "Generated $($records.Count) reviewed Wubi 86 splits; skipped $skipped unapproved rows."
}
