# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [Parameter(Mandatory = $true)]
    [string]$SourceDirectory,
    [string]$OutputPath
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (!$OutputPath) { $OutputPath = Join-Path $PSScriptRoot '..\data\emoji.tsv' }

$emojiVersion = '18.0'
$cldrVersion = '49.1'
$expected = [ordered]@{
    'emoji-test.txt'            = '8F3735CDA1F92A779D78AF67CF86066BB1F07143DC22F2AC29394D9BC57AB21A'
    'annotations-en.xml'        = '14D0E9BB5003C085250DF4AC7BD7BA1E26D92E74174D7A3A2F42DC16E07FB155'
    'annotations-zh.xml'        = '820DE5034133077D2BAA31464DE0C91E748AE3C659880C2918BF6A55E560A282'
    'annotationsDerived-en.xml' = 'A4A6C1A4C341D94179CB116623C5F44C47400A5BC55DA483423EF7430ECF622E'
    'annotationsDerived-zh.xml' = '4FFF4592DF54051E4B8EBE49F17E3B6BD9C951303F99ABEB989446B80EF64A1F'
}
$sources = @{}
foreach ($name in $expected.Keys) {
    $path = Join-Path $SourceDirectory $name
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    if ($hash -cne $expected[$name]) {
        throw "Unexpected Emoji source checksum for ${name}: $hash."
    }
    $sources[$name] = (Resolve-Path -LiteralPath $path).Path
}

function Read-EmojiAnnotations([string]$Locale) {
    $names = [Collections.Generic.Dictionary[string, string]]::new([StringComparer]::Ordinal)
    $keywords = [Collections.Generic.Dictionary[string, string]]::new([StringComparer]::Ordinal)
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Ignore
    $settings.XmlResolver = $null
    foreach ($file in "annotations-$Locale.xml", "annotationsDerived-$Locale.xml") {
        $reader = [Xml.XmlReader]::Create($sources[$file], $settings)
        $document = [Xml.XmlDocument]::new()
        try {
            $document.Load($reader)
        } finally {
            $reader.Dispose()
        }
        $language = $document.SelectSingleNode('/ldml/identity/language')
        if ($null -eq $language -or $language.GetAttribute('type') -cne $Locale) {
            throw "Expected CLDR locale '$Locale' in $file."
        }
        foreach ($annotation in $document.SelectNodes('/ldml/annotations/annotation')) {
            $key = $annotation.GetAttribute('cp')
            $type = $annotation.GetAttribute('type')
            if ($type -ceq 'tts') {
                $names.Add($key, $annotation.InnerText)
            } elseif ($type -ceq '') {
                $keywords.Add($key, $annotation.InnerText)
            } else {
                throw "Unexpected CLDR annotation type '$type' in $file."
            }
        }
    }
    return @{ Names = $names; Keywords = $keywords }
}

$en = Read-EmojiAnnotations 'en'
$zh = Read-EmojiAnnotations 'zh'
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$versionChecked = $false
$group = ''
$seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$rows = [Collections.Generic.List[string]]::new()
$rows.Add('# QiQi Emoji Catalog 1')
$rows.Add("# Unicode Emoji $emojiVersion; CLDR $cldrVersion")
$rows.Add('# Unicode data copyright (c) 1991-2026 Unicode, Inc. (Unicode License V3)')
$rows.Add("# emoji`tgroup`ten_name`ten_keywords`tzh_name`tzh_keywords")
$entryPattern = [regex]::new(
    '^(?<points>[0-9A-F]+(?: [0-9A-F]+)*)[ \t]*;[ \t]*(?<status>fully-qualified|minimally-qualified|unqualified|component)[ \t]*#')
foreach ($line in [IO.File]::ReadLines($sources['emoji-test.txt'], $utf8)) {
    if ($line -ceq "# Version: $emojiVersion") { $versionChecked = $true }
    if ($line.StartsWith('# group: ', [StringComparison]::Ordinal)) {
        $group = $line.Substring(9)
    }
    if ([string]::IsNullOrWhiteSpace($line) -or $line.StartsWith('#')) { continue }
    $entry = $entryPattern.Match($line)
    if (!$entry.Success) { throw "Invalid emoji-test.txt row: $line" }
    if ($entry.Groups['status'].Value -cne 'fully-qualified') { continue }

    $points = $entry.Groups['points'].Value
    $emoji = ($points.Split(' ') | ForEach-Object {
        [char]::ConvertFromUtf32([Convert]::ToInt32($_, 16))
    }) -join ''
    # CLDR omits VS16 in annotation keys, but output keeps the Unicode sequence intact.
    $key = $emoji.Replace([string][char]0xFE0F, '')
    if (!$seen.Add($key)) { throw "Duplicate Emoji annotation key for $points." }
    $columns = @($emoji, $group, $en.Names[$key], $en.Keywords[$key], $zh.Names[$key], $zh.Keywords[$key])
    foreach ($column in $columns) {
        if ([string]::IsNullOrWhiteSpace($column) -or $column -cmatch '[\t\r\n]|^(?:\u2191{3}|\u2205{3})$') {
            throw "Missing or invalid Emoji catalog data for $points."
        }
    }
    $rows.Add($columns -join "`t")
}
if (!$versionChecked -or $seen.Count -eq 0) {
    throw "Expected nonempty Unicode Emoji $emojiVersion data."
}

$rows.Add("# records: $($seen.Count)")
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
[IO.File]::WriteAllText($output, ($rows -join "`n") + "`n", $utf8)
Write-Output "Generated $($seen.Count) fully-qualified Emoji sequences (Unicode Emoji $emojiVersion, CLDR $cldrVersion)."
