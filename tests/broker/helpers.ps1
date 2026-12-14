# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

function Test-QiQiAdministrator {
    $principal =
        [Security.Principal.WindowsPrincipal]::new(
            [Security.Principal.WindowsIdentity]::GetCurrent())
    return $principal.IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Test-QiQiReaderCommand([string] $CommandLine) {
    return $CommandLine -match '(?:^|\s)(?:--reader|"--reader")(?:\s|$)'
}

function Get-QiQiTestStoreSubkey([string] $CommandLine) {
    if ($CommandLine -match '(?:^|\s)(?:"--store-subkey=(?<quoted>[^"]+)"|--store-subkey=(?:"(?<quoted>[^"]+)"|(?<plain>[^\s"]+)))(?:\s|$)') {
        if ($Matches['quoted']) { return $Matches['quoted'] }
        return $Matches['plain']
    }
}

function Stop-QiQiExistingBroker {
    param(
        [Parameter(Mandatory = $true)]
        [ValidateNotNullOrEmpty()]
        [string] $StoreSubkey,
        [int[]] $ExceptProcessId = @()
    )

    $sessionId =
        (Get-CimInstance `
            Win32_Process `
            -Filter "ProcessId = $PID").SessionId
    $brokers = @(
        Get-CimInstance `
            Win32_Process `
            -Filter "Name = 'QiQiIMEConfigBroker.exe' OR Name = 'QiQiIMEConfigBrokerLow.exe'" `
            -ErrorAction SilentlyContinue |
            Where-Object {
                $_.SessionId -eq $sessionId -and
                $_.ProcessId -notin $ExceptProcessId -and
                (Get-QiQiTestStoreSubkey $_.CommandLine) -eq $StoreSubkey
            })
    foreach ($broker in $brokers) {
        if (-not $broker.ExecutablePath -or -not $broker.CommandLine) {
            throw (
                'Running Broker path or command line is unavailable ' +
                "for PID $($broker.ProcessId).")
        }
        $arguments =
            [Collections.Generic.List[string]]::new()
        $arguments.Add(
            '--shutdown')
        if ($broker.Name -eq 'QiQiIMEConfigBroker.exe' -and (Test-QiQiReaderCommand $broker.CommandLine)) {
            $arguments.Add('--reader')
        }
        $subkey = Get-QiQiTestStoreSubkey $broker.CommandLine
        if ($subkey) {
            $arguments.Add(('"--store-subkey=' + $subkey + '"'))
        }
        $shutdown = Start-Process `
            -FilePath $broker.ExecutablePath `
            -ArgumentList $arguments.ToArray() `
            -WindowStyle Hidden `
            -Wait `
            -PassThru
        if ($shutdown.ExitCode -ne 0) {
            throw (
                "Existing Broker $($broker.ProcessId) " +
                "shutdown exited with code $($shutdown.ExitCode).")
        }
    }
    $deadline =
        [DateTime]::UtcNow.AddSeconds(15)
    foreach ($broker in $brokers) {
        while ([DateTime]::UtcNow -lt $deadline) {
            $process =
                Get-Process `
                    -Id $broker.ProcessId `
                    -ErrorAction SilentlyContinue
            if (-not $process) {
                break
            }
            Start-Sleep `
                -Milliseconds 50
        }
        if (Get-Process `
                -Id $broker.ProcessId `
                -ErrorAction SilentlyContinue) {
            throw (
                "Existing Broker $($broker.ProcessId) " +
                'did not exit after shutdown.')
        }
    }
}

function Start-QiQiTestLowBroker {
    param(
        [Parameter(Mandatory = $true)]
        [string] $LaunchLowPath,
        [Parameter(Mandatory = $true)]
        [string] $BrokerPath,
        [Parameter(Mandatory = $true)]
        [string] $Subkey
    )

    $output = & $LaunchLowPath $BrokerPath '-Embedding' "--store-subkey=$Subkey"
    if ($LASTEXITCODE -ne 0) {
        throw "Low Broker launcher failed for $BrokerPath (exit $LASTEXITCODE)."
    }
    return Get-Process -Id ([int]($output | Select-Object -Last 1))
}

function Get-QiQiBrokerRegistryValue {
    param(
        [Parameter(Mandatory = $true)]
        [Microsoft.Win32.RegistryHive] $Hive,
        [Parameter(Mandatory = $true)]
        [Microsoft.Win32.RegistryView] $View,
        [Parameter(Mandatory = $true)]
        [string] $Subkey,
        [string] $Name = ''
    )

    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey($Hive, $View)
    try {
        $key = $base.OpenSubKey("SOFTWARE\Classes\$Subkey")
        if (-not $key) {
            throw "Missing Broker registration in $Hive ($View): $Subkey."
        }
        try {
            $value = $key.GetValue($Name)
            if ($null -eq $value) {
                throw "Missing Broker registration value '$Name' in $Hive ($View): $Subkey."
            }
            return ,$value
        } finally {
            $key.Dispose()
        }
    } finally {
        $base.Dispose()
    }
}

function Assert-QiQiBrokerMachineRegistrationAbsent {
    param(
        [Parameter(Mandatory = $true)]
        [string] $FailurePrefix
    )

    $paths = @(
        'SOFTWARE\Classes\CLSID\{8E7B9D31-5A42-4C81-9F11-20261029000D}'
        'SOFTWARE\Classes\AppID\{8E7B9D31-5A42-4C81-9F11-20261029000E}'
        'SOFTWARE\Classes\CLSID\{8E7B9D31-5A42-4C81-9F11-20261029000F}'
        'SOFTWARE\Classes\AppID\{8E7B9D31-5A42-4C81-9F11-202610290010}'
        'SOFTWARE\Classes\CLSID\{8E7B9D31-5A42-4C81-9F11-202610290020}'
        'SOFTWARE\Classes\Interface\{8E7B9D31-5A42-4C81-9F11-202610290020}'
        'SOFTWARE\Classes\Interface\{8E7B9D31-5A42-4C81-9F11-202610290021}'
        'SOFTWARE\Classes\Interface\{8E7B9D31-5A42-4C81-9F11-202610290023}')
    $views =
        if ([Environment]::Is64BitOperatingSystem) {
            @(
                [Microsoft.Win32.RegistryView]::Registry64
                [Microsoft.Win32.RegistryView]::Registry32)
        } else {
            @([Microsoft.Win32.RegistryView]::Default)
        }
    foreach ($view in $views) {
        $base =
            [Microsoft.Win32.RegistryKey]::OpenBaseKey(
                [Microsoft.Win32.RegistryHive]::LocalMachine,
                $view)
        try {
            foreach ($path in $paths) {
                $key = $base.OpenSubKey($path)
                if ($key) {
                    $key.Dispose()
                    throw (
                        "$FailurePrefix " +
                        "$($view.ToString()) $path")
                }
            }
        } finally {
            $base.Dispose()
        }
    }
}

function Test-QiQiBrokerRegistrationPresent {
    param(
        [Parameter(Mandatory = $true)]
        [Microsoft.Win32.RegistryHive] $Hive
    )

    $paths = @(
        'SOFTWARE\Classes\CLSID\{8E7B9D31-5A42-4C81-9F11-20261029000D}'
        'SOFTWARE\Classes\CLSID\{8E7B9D31-5A42-4C81-9F11-20261029000F}')
    $views =
        if ([Environment]::Is64BitOperatingSystem) {
            @(
                [Microsoft.Win32.RegistryView]::Registry64
                [Microsoft.Win32.RegistryView]::Registry32)
        } else {
            @([Microsoft.Win32.RegistryView]::Default)
        }
    foreach ($view in $views) {
        $base =
            [Microsoft.Win32.RegistryKey]::OpenBaseKey(
                $Hive,
                $view)
        try {
            foreach ($path in $paths) {
                $key = $base.OpenSubKey($path)
                if ($key) {
                    $key.Dispose()
                    return $true
                }
            }
        } finally {
            $base.Dispose()
        }
    }
    return $false
}

function Read-QiQiBrokerLogTail {
    param(
        [Parameter(Mandatory = $true)]
        [string] $Path,
        [long] $Start = 0
    )

    $stream =
        [IO.FileStream]::new(
            $Path,
            [IO.FileMode]::Open,
            [IO.FileAccess]::Read,
            [IO.FileShare]::ReadWrite)
    try {
        if ($stream.Length -le $Start) {
            return ''
        }
        $stream.Position = $Start
        $reader =
            [IO.StreamReader]::new(
                $stream,
                [Text.UTF8Encoding]::new(
                    $false),
                $true,
                1024,
                $true)
        try {
            return $reader.ReadToEnd()
        } finally {
            $reader.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

function Wait-QiQiBrokerReady {
    param(
        [Parameter(Mandatory = $true)]
        [Diagnostics.Process] $Process,
        [Parameter(Mandatory = $true)]
        [string] $DiagnosticLog,
        [long] $DiagnosticLogStart = 0,
        [int] $TimeoutMilliseconds = 15000
    )

    $deadline =
        [DateTime]::UtcNow.AddMilliseconds(
            $TimeoutMilliseconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ($Process.HasExited) {
            throw (
                'Broker exited during startup with code ' +
                "$($Process.ExitCode).")
        }
        if (Test-Path `
                -LiteralPath $DiagnosticLog `
                -PathType Leaf) {
            $tail =
                Read-QiQiBrokerLogTail `
                    -Path $DiagnosticLog `
                    -Start $DiagnosticLogStart
            $readyPattern =
                'Broker started .*' +
                "pid=$($Process.Id)\)"
            if ($tail -match $readyPattern) {
                return
            }
        }
        Start-Sleep -Milliseconds 50
    }
    throw (
        'Broker class factory did not become ready ' +
        "within $TimeoutMilliseconds ms.")
}
