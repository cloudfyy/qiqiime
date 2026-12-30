# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

param(
    [Parameter(Mandatory = $true)]
    [string]$PackageDirectory,
    [Parameter(Mandatory = $true)]
    [string]$Version
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Read-MsiTable($Database, [string]$Table, [string[]]$Columns) {
    $select = ($Columns | ForEach-Object { '`' + $_ + '`' }) -join ", "
    $view = $Database.OpenView('SELECT ' + $select + ' FROM `' + $Table + '`')
    try {
        [void]$view.Execute()
        while ($null -ne ($record = $view.Fetch())) {
            try {
                $row = @{}
                for ($i = 0; $i -lt $Columns.Count; $i++) {
                    $row[$Columns[$i]] = $record.StringData($i + 1)
                }
                $row
            } finally {
                [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($record)
            }
        }
    } finally {
        [void]$view.Close()
        [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
    }
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zipName = "QiQiIME-v$Version-win-x64-x86"
$zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $PackageDirectory "$zipName.zip"))
try {
    foreach ($relative in @("data/wubiglyphs.dat", "licenses/ARPHICPL.TXT")) {
        $name = ($relative -split '/')[-1]
        $entries = @($zip.Entries | Where-Object { ($_.FullName -split '[/\\]')[-1] -eq $name })
        Assert-True ($entries.Count -eq 1 -and $entries[0].Length -gt 0 -and
            $entries[0].FullName.Replace('\', '/') -eq "$zipName/$relative") "Expected one $relative in $zipName.zip."
    }
} finally {
    $zip.Dispose()
}

$installer = New-Object -ComObject WindowsInstaller.Installer
$upgradeCodes = @{}
$componentIds = @{}
$productCodes = @()
$expectedLicenses = @(
    "Apache-2.0.txt", "rime-wubi86-jidian-MIT.txt", "wubi-haifeng-BSD-3-Clause.txt",
    "microsoft-gsl-MIT.txt", "nlohmann-json-MIT.txt", "miniz-MIT.txt",
    "ftxui-MIT.txt", "Unicode-3.0.txt"
)
try {
    foreach ($arch in @("x64", "x86")) {
        $nativeSuffix = $arch.ToUpperInvariant()
        $nativeDirectory = "Dir$nativeSuffix"
        $systemDirectory = if ($arch -eq "x64") { "System64Folder" } else { "SystemFolder" }
        $programFiles = if ($arch -eq "x64") { "ProgramFiles64Folder" } else { "ProgramFilesFolder" }
        $guidPrefix = if ($arch -eq "x64") { "20261029" } else { "20261111" }
        foreach ($culture in @("zh-CN", "en-US")) {
            $path = Join-Path $PackageDirectory "QiQiIME-v$Version-win-$arch-$culture.msi"
            Assert-True (Test-Path -LiteralPath $path -PathType Leaf) "Missing MSI: $path"
            $database = $installer.OpenDatabase((Get-Item -LiteralPath $path).FullName, 0)
            try {
                $properties = @{}
                foreach ($row in (Read-MsiTable $database "Property" @("Property", "Value"))) {
                    $properties[$row.Property] = $row.Value
                }
                Assert-True ($properties.ProductVersion -eq $Version) "Incorrect version in $path"
                $lcid = if ($culture -eq "zh-CN") { "2052" } else { "1033" }
                Assert-True ($properties.ProductLanguage -eq $lcid) "Incorrect language in $path"
                Assert-True ($properties.UpgradeCode -eq "{8E7B9D31-5A42-4C81-9F11-$($guidPrefix)9999}") "Upgrade identity changed in $path"
                Assert-True ($properties.ProductCode -notin $productCodes) "ProductCode reused between packages."
                $productCodes += $properties.ProductCode
                $upgradeCodes[$arch] = $properties.UpgradeCode
                $upgrades = @(Read-MsiTable $database "Upgrade" @("UpgradeCode", "VersionMin", "VersionMax", "Language", "Attributes", "ActionProperty"))
                $sameVersion = @($upgrades | Where-Object ActionProperty -eq "QIQI_SAME_VERSION_DETECTED")
                Assert-True ($sameVersion.Count -eq 1 -and $sameVersion[0].UpgradeCode -eq $properties.UpgradeCode -and
                    $sameVersion[0].VersionMin -eq $Version -and $sameVersion[0].VersionMax -eq $Version -and
                    !$sameVersion[0].Language -and [int]$sameVersion[0].Attributes -eq 0x302 -and
                    $properties.SecureCustomProperties.Split(';') -contains "QIQI_SAME_VERSION_DETECTED") `
                    "Same-version detection must be language-neutral, detect-only, and available to the execute sequence."
                $older = @($upgrades | Where-Object ActionProperty -eq "WIX_UPGRADE_DETECTED")
                Assert-True ($older.Count -eq 1 -and $older[0].UpgradeCode -eq $properties.UpgradeCode -and
                    $older[0].VersionMax -eq $Version -and !$older[0].Language -and
                    ([int]$older[0].Attributes -band 0x202) -eq 0) "Major upgrades must replace only older versions, in either language."
                $launch = @(Read-MsiTable $database "LaunchCondition" @("Condition", "Description"))
                Assert-True (@($launch | Where-Object { $_.Condition -eq "Installed OR NOT QIQI_SAME_VERSION_DETECTED" -and
                    -not [string]::IsNullOrWhiteSpace($_.Description) }).Count -eq 1) "Duplicate-version gate must preserve maintenance."
                $summary = $database.SummaryInformation(0)
                try {
                    $platform = if ($arch -eq "x64") { "x64" } else { "Intel" }
                    Assert-True ($summary.Property(7) -eq "$platform;$lcid") "Incorrect MSI platform in $path"
                } finally {
                    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($summary)
                }

                $directories = @(Read-MsiTable $database "Directory" @("Directory", "Directory_Parent"))
                $install = @($directories | Where-Object { $_.Directory -eq "INSTALLFOLDER" })
                Assert-True ($install.Count -eq 1 -and $install[0].Directory_Parent -eq $programFiles) "Incorrect Program Files directory in $path"
                $components = @(Read-MsiTable $database "Component" @("Component", "ComponentId", "Directory_", "Attributes"))
                $ids = @($components | ForEach-Object { $_.ComponentId } | Sort-Object)
                if ($componentIds.ContainsKey($arch)) {
                    Assert-True (@(Compare-Object $componentIds[$arch] $ids).Count -eq 0) "Component identity differs between languages."
                }
                $componentIds[$arch] = $ids
                foreach ($component in $components) {
                    $is64 = ([int]$component.Attributes -band 256) -ne 0
                    Assert-True ($is64 -eq ($arch -eq "x64")) "Unexpected component bitness in $path"
                    $suffix = switch ($component.Component) {
                        "CmpDllX64" { "0101" }
                        "CmpDllX86" { "0102" }
                        "CmpSharedData" { "0103" }
                        "CmpScripts" { "0104" }
                        "CmpDocs" { "0105" }
                        "CmpStartMenuShortcuts" { "0106" }
                        "CmpLicenses" { "0107" }
                        "CmpConfigBrokerLowX64" { "0112" }
                        "CmpConfigBrokerLowX86" { "0113" }
                        "CmpBrokerLauncher" { "0114" }
                        "CmpWubiAnnotatorX64" { "0118" }
                        "CmpWubiAnnotatorX86" { "0119" }
                        "CmpRuntimeDataPack" { "0120" }
                        "CmpWubiGlyphPack" { "0121" }
                        "CmpWubiGlyphLicense" { "0122" }
                        default { throw "Unexpected component: $($component.Component)" }
                    }
                    Assert-True ($component.ComponentId -eq "{8E7B9D31-5A42-4C81-9F11-$guidPrefix$suffix}") "Component upgrade identity changed in $path"
                }
                $files = @(Read-MsiTable $database "File" @("File", "Component_", "FileName"))
                $expectedBaseFileCount = if ($arch -eq "x64") { 34 } else { 25 }
                $expectedFileCount = $expectedBaseFileCount + 3 + $expectedLicenses.Count
                Assert-True ($files.Count -eq $expectedFileCount) "Unexpected payload count in ${path}: expected $expectedFileCount, found $($files.Count)."
                $pack = @($files | Where-Object { $_.FileName.Split('|')[-1] -eq 'qiqiime-data.dat' })
                $packComponent = @($components | Where-Object Component -eq 'CmpRuntimeDataPack')
                Assert-True ($pack.Count -eq 1 -and $pack[0].Component_ -eq 'CmpRuntimeDataPack' -and
                    $packComponent.Count -eq 1 -and $packComponent[0].Directory_ -eq 'DirData') `
                    "Expected one shared data\qiqiime-data.dat in $path"
                foreach ($glyphFile in @(
                    @{ Name = "wubiglyphs.dat"; Component = "CmpWubiGlyphPack"; Directory = "DirData" },
                    @{ Name = "ARPHICPL.TXT"; Component = "CmpWubiGlyphLicense"; Directory = "DirLicenses" }
                )) {
                    $payload = @($files | Where-Object { $_.FileName.Split('|')[-1] -eq $glyphFile.Name })
                    $component = @($components | Where-Object Component -eq $glyphFile.Component)
                    Assert-True ($payload.Count -eq 1 -and $payload[0].Component_ -eq $glyphFile.Component -and
                        $component.Count -eq 1 -and $component[0].Directory_ -eq $glyphFile.Directory) `
                        "Expected one $($glyphFile.Name) in $($glyphFile.Directory) in $path."
                }
                $documentation = @($files | Where-Object { $_.Component_ -eq "CmpDocs" } | ForEach-Object { $_.FileName.Split('|')[-1] })
                foreach ($name in @("LICENSE", "README.md", "README.en.md", "PRIVACY.md", "CODE_SIGNING.md", "THIRD_PARTY_NOTICES.md", "install.md", "log.md", "release-notes.md")) {
                    Assert-True ($name -in $documentation) "Missing documentation $name in $path"
                }
                $licenseDirectory = @($directories | Where-Object { $_.Directory -eq "DirLicenses" })
                Assert-True ($licenseDirectory.Count -eq 1 -and $licenseDirectory[0].Directory_Parent -eq "INSTALLFOLDER") "Incorrect license directory in $path"
                $licenseComponent = @($components | Where-Object { $_.Component -eq "CmpLicenses" })
                Assert-True ($licenseComponent.Count -eq 1 -and $licenseComponent[0].Directory_ -eq "DirLicenses") "Incorrect license component in $path"
                $licenses = @($files | Where-Object { $_.Component_ -eq "CmpLicenses" } | ForEach-Object { $_.FileName.Split('|')[-1] })
                foreach ($name in $expectedLicenses) {
                    Assert-True ($name -in $licenses) "Missing third-party license $name in $path"
                }
                foreach ($payloadArch in $(if ($arch -eq "x64") { @("X64", "X86") } else { @("X86") })) {
                    $payload = @($files | Where-Object { $_.Component_ -eq "CmpDll$payloadArch" })
                    Assert-True ($payload.Count -eq 7) "Missing runtime files in $path"
                    $names = @($payload | ForEach-Object { $_.FileName.Split('|')[-1] })
                    foreach ($name in @("qiqiime.dll", "QiQiIMESettings.exe", "QiQiIMEDictManager.exe", "QiQiIMELogMonitor.exe", "QiQiIMEDiag.exe", "QiQiIMEConfigBroker.exe", "QiQiIMEConfigProxy.dll")) {
                        Assert-True ($name -in $names) "Missing $name in $path"
                    }
                    $reader = @($files | Where-Object { $_.Component_ -eq "CmpConfigBrokerLow$payloadArch" })
                    $readerComponent = @($components | Where-Object { $_.Component -eq "CmpConfigBrokerLow$payloadArch" })
                    Assert-True ($reader.Count -eq 1 -and $reader[0].FileName.Split('|')[-1] -eq 'QiQiIMEConfigBrokerLow.exe' -and
                        $readerComponent.Count -eq 1 -and $readerComponent[0].Directory_ -eq "Dir$payloadArch") `
                        "Missing dedicated Low reader for $payloadArch in $path"
                    $annotator = @($files | Where-Object File -eq "FileWubiAnnotatorExe$payloadArch")
                    $annotatorComponent = @($components | Where-Object Component -eq "CmpWubiAnnotator$payloadArch")
                    Assert-True ($annotator.Count -eq 1 -and $annotator[0].FileName.Split('|')[-1] -eq 'QiQiIMEWubiAnnotator.exe' -and
                        $annotator[0].Component_ -eq "CmpWubiAnnotator$payloadArch" -and
                        $annotatorComponent.Count -eq 1 -and $annotatorComponent[0].Directory_ -eq "Dir$payloadArch") `
                        "Missing Wubi Stroke Annotator for $payloadArch in $path"
                }
                if ($arch -eq "x86") {
                    Assert-True (@($directories | Where-Object { $_.Directory -eq "DirX64" }).Count -eq 0) "x86 MSI contains x64 directory."
                }
                $launcher = @($files | Where-Object { $_.FileName.Split('|')[-1] -eq 'QiQiIMEBrokerLauncher.exe' })
                $launcherComponent = @($components | Where-Object Component -eq 'CmpBrokerLauncher')
                Assert-True ($launcher.Count -eq 1 -and $launcher[0].Component_ -eq 'CmpBrokerLauncher' -and
                    $launcherComponent.Count -eq 1 -and $launcherComponent[0].Directory_ -eq $nativeDirectory) `
                    "Only the native Launcher belongs in the MSI."
                $runEntry = @(Read-MsiTable $database "Registry" @("Name", "Component_") |
                    Where-Object { $_.Name -eq 'QiQiIMEBrokerLauncher' -or $_.Component_ -eq 'CmpBrokerLauncher' })
                Assert-True ($runEntry.Count -eq 0) "MSI must not register unconditional Launcher startup."
                $logonSearch = @(Read-MsiTable $database "RegLocator" @("Root", "Key", "Name") |
                    Where-Object Name -eq 'RestrictedAppPersistence')
                Assert-True ($logonSearch.Count -eq 1 -and [int]$logonSearch[0].Root -eq 1 -and
                    $logonSearch[0].Key -eq 'Software\QiQiIME') "Launcher repair must read the initiating user's preference."
                $shortcuts = @(Read-MsiTable $database "Shortcut" @("Shortcut", "Target", "WkDir", "Component_"))
                Assert-True ($shortcuts.Count -eq 5) "Incorrect shortcut count in $path"
                foreach ($shortcut in $shortcuts) {
                    $fileId = switch ($shortcut.Shortcut) {
                        "SettingsShortcut" { "FileSettingsExe$nativeSuffix" }
                        "DictManagerShortcut" { "FileDictManagerExe$nativeSuffix" }
                        "LogMonitorShortcut" { "FileLogMonitorExe$nativeSuffix" }
                        "DiagShortcut" { "FileDiagExe$nativeSuffix" }
                        "WubiAnnotatorShortcut" { "FileWubiAnnotatorExe$nativeSuffix" }
                        default { throw "Unexpected shortcut: $($shortcut.Shortcut)" }
                    }
                    Assert-True ($shortcut.Target -eq "[#$fileId]" -and $shortcut.WkDir -eq $nativeDirectory) "Shortcut must launch the native tool in $path"
                }

                $actions = @(Read-MsiTable $database "CustomAction" @("Action", "Type", "Source", "Target"))
                $sequence = @(Read-MsiTable $database "InstallExecuteSequence" @("Action", "Condition", "Sequence"))
                Assert-True (-not $properties.ContainsKey("QIQI_REMOVE_USER_DATA")) "User data deletion must not be enabled by default."
                foreach ($choice in @("QIQI_REMOVE_USER_DATA", "QIQI_REMOVE_CONFIGURATION", "QIQI_REMOVE_DICTIONARIES")) {
                    Assert-True (-not $properties.ContainsKey($choice)) "Cleanup options must retain data by default."
                    Assert-True ($choice -in $properties.SecureCustomProperties.Split(';')) "Uninstall consent must reach the execute sequence."
                }
                $cleanup = @($actions | Where-Object { $_.Action -eq "ExecuteCleanup" })
                Assert-True ($cleanup.Count -eq 1 -and $cleanup[0].Source -eq "InstallerActions" -and $cleanup[0].Target -eq "ExecuteCleanup") "Missing embedded cleanup action."
                Assert-True (([int]$cleanup[0].Type -band 3584) -eq 3584 -and ([int]$cleanup[0].Type -band 64) -ne 0) "Cleanup must be elevated commit without rollback on incomplete cleanup."
                $cleanupSequence = @($sequence | Where-Object { $_.Action -eq "ExecuteCleanup" })
                Assert-True ($cleanupSequence.Count -eq 1 -and $cleanupSequence[0].Condition -eq 'Installed AND REMOVE="ALL" AND NOT UPGRADINGPRODUCTCODE AND ExecuteCleanup') "Cleanup must be explicit uninstall with a prepared request."
                $prompt = @($actions | Where-Object { $_.Action -eq "ChooseUninstallData" })
                Assert-True ($prompt.Count -eq 1 -and [int]$prompt[0].Type -eq 1 -and
                    $prompt[0].Source -eq "InstallerActions" -and $prompt[0].Target -eq "ChooseUninstallData") "Missing immediate native MSI wizard action."
                $promptSequence = @($sequence | Where-Object { $_.Action -eq "ChooseUninstallData" })
                Assert-True ($promptSequence.Count -eq 1 -and
                    $promptSequence[0].Condition -eq 'Installed AND REMOVE="ALL" AND NOT UPGRADINGPRODUCTCODE') "Wizard must exclude upgrades and non-uninstall operations."
                Assert-True ($properties.ContainsKey("QIQI_WIZARD_CONFIGURATION") -and $properties.ContainsKey("QIQI_WIZARD_DICTIONARIES")) "Missing localized independent uninstall choices."
                $binaryRows = @(Read-MsiTable $database "Binary" @("Name"))
                Assert-True (@($binaryRows | Where-Object { $_.Name -eq "InstallerActions" }).Count -eq 1) "Prompt DLL must be embedded in the MSI."
                $controls = @(Read-MsiTable $database "Control" @("Dialog_", "Type", "Property"))
                Assert-True (@($controls | Where-Object { $_.Dialog_ -eq "UninstallProgressDlg" -and $_.Type -eq "ProgressBar" }).Count -eq 1) "Missing full-UI uninstall progress."
                $uiSequence = @(Read-MsiTable $database "InstallUISequence" @("Action", "Condition", "Sequence"))
                Assert-True (@($uiSequence | Where-Object { $_.Action -eq "ChooseUninstallData" -and $_.Condition -eq 'Installed AND REMOVE="ALL" AND NOT UPGRADINGPRODUCTCODE' }).Count -eq 1) "Missing full-UI uninstall choices."
                foreach ($id in @("RegX86", "UnregX86", "EnableUserProfile", "DeactivateUserProfile", "GrantAppContainerAcl", "RegisterConfigBroker", "ShutdownConfigBroker", "UnregisterConfigBroker")) {
                    Assert-True (@($actions | Where-Object { $_.Action -eq $id }).Count -eq 1) "Missing action $id in $path"
                }
                foreach ($action in $actions) {
                    if ($action.Action -in @("EnableUserProfile", "DeactivateUserProfile")) {
                        Assert-True ($action.Source -eq $nativeDirectory -and $action.Target.StartsWith("[$systemDirectory]regsvr32.exe ") -and $action.Target.Contains("[$nativeDirectory]qiqiime.dll")) "User profile action uses the wrong architecture in $path"
                    }
                    if ($action.Action -in @("RegX86", "UnregX86")) {
                        Assert-True ($action.Source -eq "DirX86" -and $action.Target.StartsWith("[SystemFolder]regsvr32.exe ")) "x86 action uses the wrong registration tool in $path"
                    }
                    if ($action.Action -eq "GrantAppContainerAcl") {
                        Assert-True ($action.Target.StartsWith("[$systemDirectory]icacls.exe ")) "ACL action uses the wrong system directory in $path"
                    }
                }
                $ordered = @{}
                foreach ($row in $sequence) { $ordered[$row.Action] = [int]$row.Sequence }
                $uiOrdered = @{}
                foreach ($row in $uiSequence) { $uiOrdered[$row.Action] = [int]$row.Sequence }
                foreach ($order in @($ordered, $uiOrdered)) {
                    Assert-True ($order.ContainsKey("FindRelatedProducts") -and $order.ContainsKey("LaunchConditions") -and
                        $order.FindRelatedProducts -lt $order.LaunchConditions) "Duplicate products must be detected before launch conditions in both sequences."
                }
                Assert-True ($ordered.RemoveFiles -lt $ordered.ExecuteCleanup -and $ordered.ExecuteCleanup -lt $ordered.InstallFinalize) "Cleanup must be scheduled after file removal and before commit."
                Assert-True ($ordered.InstallFinalize -lt $ordered.CompleteUninstall) "Cleanup results must be reported after commit."
                Assert-True ($ordered.CheckInstallPendingCleanup -lt $ordered.FindRelatedProducts) "Restart gate must precede upgrade detection/removal."
                Assert-True ($ordered.GrantAppContainerAcl -lt $ordered.RegX86 -and $ordered.RegX86 -lt $ordered.EnableUserProfile) "Registration order changed in $path"
                Assert-True ($ordered.RegX86 -lt $ordered.RegisterConfigBroker) "Broker must register after the native TSF COM registration in $path"
                Assert-True ($ordered.DeactivateUserProfile -lt $ordered.InstallValidate) "Profile must deactivate before lock checks."
                Assert-True ($ordered.ShutdownConfigBroker -lt $ordered.DeactivateUserProfile) "Broker must stop before uninstall lock checks in $path"
                $launcherShutdown = @($actions | Where-Object Action -eq 'ShutdownBrokerLauncher')
                $launcherSequence = @($sequence | Where-Object Action -eq 'ShutdownBrokerLauncher')
                $launcherMaintenance = 'Installed AND (?CmpBrokerLauncher=3) AND (REMOVE="ALL" OR REINSTALL)'
                Assert-True ($launcherShutdown.Count -eq 1 -and [int]$launcherShutdown[0].Type -eq 34 -and
                    $launcherShutdown[0].Source -eq $nativeDirectory -and
                    $launcherShutdown[0].Target -eq "`"[$nativeDirectory]QiQiIMEBrokerLauncher.exe`" --shutdown" -and
                    $launcherSequence.Count -eq 1 -and $ordered.ShutdownBrokerLauncher -lt $ordered.ShutdownConfigBroker -and
                    $launcherSequence[0].Condition -eq $launcherMaintenance) `
                    "Maintenance must stop the installed Launcher before stopping the Broker."
                $syncLogon = @($sequence | Where-Object Action -eq 'SyncLauncherLogon')
                $syncAction = @($actions | Where-Object Action -eq 'SyncLauncherLogon')
                $suspendLogon = @($sequence | Where-Object Action -eq 'SuspendLauncherLogon')
                $suspendAction = @($actions | Where-Object Action -eq 'SuspendLauncherLogon')
                $removeLogon = @($sequence | Where-Object Action -eq 'RemoveLauncherLogon')
                $rollbackLogon = @($sequence | Where-Object Action -eq 'RestoreLauncherLogonOnRollback')
                $fullRemoval = 'Installed AND (?CmpBrokerLauncher=3) AND REMOVE="ALL" AND NOT UPGRADINGPRODUCTCODE'
                Assert-True ($syncAction.Count -eq 1 -and ([int]$syncAction[0].Type -band 3584) -eq 1536 -and
                    $syncLogon.Count -eq 1 -and $ordered.InstallFiles -lt $ordered.SyncLauncherLogon -and
                    $syncLogon[0].Condition -eq '(NOT Installed OR REINSTALL) AND QIQI_RESTRICTED_APP_PERSISTENCE="#1"') `
                    "Only an already opted-in user should receive a login entry at commit, without elevation."
                Assert-True ($removeLogon.Count -eq 1 -and $rollbackLogon.Count -eq 1 -and
                    $removeLogon[0].Condition -eq $fullRemoval -and $rollbackLogon[0].Condition -eq $launcherMaintenance -and
                    $suspendAction.Count -eq 1 -and ([int]$suspendAction[0].Type -band 3584) -eq 1024 -and
                    $suspendAction[0].Source -eq $nativeDirectory -and
                    $suspendAction[0].Target -eq "`"[$nativeDirectory]QiQiIMEBrokerLauncher.exe`" --suspend-logon" -and
                    $suspendLogon.Count -eq 1 -and $suspendLogon[0].Condition -eq $launcherMaintenance -and
                    $ordered.InstallInitialize -lt $ordered.RestoreLauncherLogonOnRollback -and
                    $ordered.RestoreLauncherLogonOnRollback -lt $ordered.SuspendLauncherLogon -and
                    $ordered.SuspendLauncherLogon -lt $ordered.RemoveLauncherLogon -and
                    $ordered.RemoveLauncherLogon -lt $ordered.RemoveFiles) "Cleanup must preserve upgrades and support rollback."
                Assert-True ($ordered.ChooseUninstallData -lt $ordered.PrepareUninstall -and $ordered.PrepareUninstall -lt $ordered.DeactivateUserProfile) "Ask before changing the user's active input profile."
                Assert-True ($ordered.InstallInitialize -lt $ordered.UnregX86) "Unregister must run inside the install transaction."
                Assert-True ($ordered.InstallInitialize -lt $ordered.UnregisterConfigBroker) "Broker unregister must run inside the install transaction in $path."
                if ($arch -eq "x64") {
                    Assert-True ($ordered.GrantAppContainerAcl -lt $ordered.RegX64 -and $ordered.RegX64 -lt $ordered.RegX86) "x64 must register before WOW64."
                    Assert-True ($ordered.UnregX86 -lt $ordered.UnregX64) "WOW64 must unregister before x64."
                } else {
                    Assert-True (@($actions | Where-Object { $_.Action -in @("RegX64", "UnregX64") -or $_.Target -match 'System64Folder|DirX64' }).Count -eq 0) "x86 MSI contains x64 actions."
                    Assert-True (-not $ordered.ContainsKey("RegX64") -and -not $ordered.ContainsKey("UnregX64")) "x86 MSI schedules x64 actions."
                    Assert-True (@($launch | Where-Object { $_.Condition -eq "Installed OR NOT VersionNT64" -and -not [string]::IsNullOrWhiteSpace($_.Description) }).Count -eq 1) "x86 MSI must reject new installs on x64 Windows."
                }
                Write-Host "Verified MSI platform, payload, identities, shortcuts and registration: $path"
            } finally {
                [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($database)
            }
        }
    }
    Assert-True ($upgradeCodes.x64 -ne $upgradeCodes.x86) "Architectures must have independent upgrade identities."
    Assert-True (@($componentIds.x64 | Where-Object { $_ -in $componentIds.x86 }).Count -eq 0) "Architectures must not share component identities."
} finally {
    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($installer)
}
