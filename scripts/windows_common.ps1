Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$script:DeinTunesRoot = Split-Path -Parent $PSScriptRoot

function Get-PythonInfo([string]$Executable) {
    if (-not (Test-Path -LiteralPath $Executable -PathType Leaf) -or $Executable -match '\\WindowsApps\\') { return $null }
    try {
        $code = "import json,sys,struct,platform,sysconfig; print(json.dumps(dict(path=sys.executable,version=platform.python_version(),minor=sys.version_info.minor,major=sys.version_info.major,bits=struct.calcsize('P')*8,implementation=platform.python_implementation(),free_threaded=bool(sysconfig.get_config_var('Py_GIL_DISABLED')))))"
        $output = & $Executable -I -c $code 2>$null
        if ($LASTEXITCODE -ne 0) { return $null }
        $info = ($output -join "`n") | ConvertFrom-Json
        if ($info.major -eq 3 -and $info.minor -in @(12,13) -and $info.bits -eq 64 -and $info.implementation -eq 'CPython' -and -not $info.free_threaded) { return $info }
    } catch { }
    return $null
}

function Find-Pythons {
    $paths = [System.Collections.Generic.List[string]]::new()
    $paths.Add((Join-Path $script:DeinTunesRoot '.venv\Scripts\python.exe'))
    $portableInfo = Get-PythonInfo (Join-Path $script:DeinTunesRoot 'runtime\python\python.exe')
    if ($portableInfo) { Write-Host "Portable Python $($portableInfo.version) im Programmordner bereits vorhanden." }
    foreach ($name in @('python.exe','python3.exe')) {
        foreach ($command in @(Get-Command $name -CommandType Application -All -ErrorAction SilentlyContinue)) { $paths.Add($command.Source) }
    }
    foreach ($registry in @('HKCU:\Software\Python\PythonCore','HKLM:\Software\Python\PythonCore')) {
        if (Test-Path $registry) {
            foreach ($version in Get-ChildItem $registry) {
                $key = Join-Path $version.PSPath 'InstallPath'
                if (Test-Path $key) { $paths.Add((Join-Path (Get-Item $key).GetValue('') 'python.exe')) }
            }
        }
    }
    $launcher = Get-Command py.exe -CommandType Application -ErrorAction SilentlyContinue
    if ($launcher -and $launcher.Source -notmatch '\\WindowsApps\\') {
        try {
            foreach ($line in @(& $launcher.Source -0p 2>$null)) {
                if ($line -match '([A-Za-z]:\\.+python(?:\d+(?:\.\d+)?)?\.exe)\s*$') { $paths.Add($Matches[1].Trim()) }
            }
        } catch { }
    }
    $seen = @{}
    foreach ($path in $paths | Select-Object -Unique) {
        $info = Get-PythonInfo $path
        if ($info -and -not $seen.ContainsKey($info.path)) { $seen[$info.path] = $true; $info }
    }
}

function Read-Choice([string]$Title, [System.Collections.IDictionary]$Choices, [string]$Default) {
    Write-Host "`n$Title"
    foreach ($key in $Choices.Keys) { Write-Host "  [$key] $($Choices[$key])" }
    while ($true) {
        $answer = Read-Host "Auswahl [Enter = $Default, Q = Abbrechen]"
        if ([string]::IsNullOrWhiteSpace($answer)) { return $Default }
        if ($answer -eq 'q') { throw 'Einrichtung abgebrochen.' }
        if ($Choices.Contains($answer)) { return $answer }
        Write-Host 'Bitte eine der angezeigten Optionen waehlen.'
    }
}

function Get-VerifiedDownload([string]$Url, [string]$Destination, [string]$Sha256) {
    if ($Sha256 -notmatch '^[a-fA-F0-9]{64}$' -or -not $Url.StartsWith('https://')) { throw 'Ungueltige Download-Pruefsumme oder URL.' }
    if ((Test-Path -LiteralPath $Destination) -and (Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -eq $Sha256) { return }
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    New-Item -ItemType Directory -Force -Path (Split-Path $Destination) | Out-Null
    $partial = "$Destination.partial"
    Write-Host "Download: $Url"
    $oldProgress = $ProgressPreference
    try {
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $partial -TimeoutSec 600
        if ((Get-FileHash -LiteralPath $partial -Algorithm SHA256).Hash -ne $Sha256) { throw 'SHA-256 stimmt nicht. Die Datei wird nicht verwendet.' }
        Move-Item -LiteralPath $partial -Destination $Destination -Force
    } finally {
        $ProgressPreference = $oldProgress
        if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial -Force }
    }
}

function Expand-VerifiedZip([string]$Archive, [string]$Destination) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $base = [IO.Path]::GetFullPath($Destination).TrimEnd('\') + '\'
    $zip = [IO.Compression.ZipFile]::OpenRead($Archive)
    try {
        foreach ($entry in $zip.Entries) {
            $path = [IO.Path]::GetFullPath((Join-Path $base $entry.FullName))
            if (-not $path.StartsWith($base, [StringComparison]::OrdinalIgnoreCase) -or $entry.FullName.Contains(':')) { throw 'Unsicherer Pfad im ZIP-Archiv.' }
        }
    } finally { $zip.Dispose() }
    Expand-Archive -LiteralPath $Archive -DestinationPath $Destination -Force
}

function Test-MediaTool([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $false }
    try { $null = & $Path -version 2>$null; return $LASTEXITCODE -eq 0 } catch { return $false }
}

function Find-MediaTools {
    $result = @{}
    foreach ($name in @('ffmpeg','ffprobe')) {
        $candidates = @((Join-Path $script:DeinTunesRoot "runtime\ffmpeg\bin\$name.exe"), (Join-Path $env:LOCALAPPDATA "Programs\DeinTunes-Tools\ffmpeg\bin\$name.exe"), (Join-Path $env:LOCALAPPDATA "Programs\PodSync-Tools\ffmpeg\bin\$name.exe"), "C:\Program Files\ffmpeg\bin\$name.exe", "C:\ffmpeg\bin\$name.exe")
        $candidates += @(Get-Command "$name.exe" -CommandType Application -All -ErrorAction SilentlyContinue | ForEach-Object Source)
        foreach ($candidate in $candidates) {
            if (Test-MediaTool $candidate) { $result[$name] = $candidate; break }
        }
    }
    return $result
}

function Find-FingerprintTool {
    $candidates = @((Join-Path $script:DeinTunesRoot 'runtime\chromaprint\fpcalc.exe'), (Join-Path $env:LOCALAPPDATA 'Programs\DeinTunes-Tools\chromaprint\fpcalc.exe'), (Join-Path $env:LOCALAPPDATA 'Programs\PodSync-Tools\chromaprint\fpcalc.exe'), 'C:\Program Files\fpcalc\fpcalc.exe')
    $candidates += @(Get-Command fpcalc.exe -CommandType Application -All -ErrorAction SilentlyContinue | ForEach-Object Source)
    foreach ($candidate in $candidates) { if (Test-MediaTool $candidate) { return $candidate } }
    return $null
}

function Get-ConfiguredPath([string]$Path) {
    if ([IO.Path]::IsPathRooted($Path)) { return $Path }
    return [IO.Path]::GetFullPath((Join-Path $script:DeinTunesRoot $Path))
}

function ConvertTo-SavedPath([string]$Path) {
    $base = [IO.Path]::GetFullPath($script:DeinTunesRoot).TrimEnd('\') + '\'
    $full = [IO.Path]::GetFullPath($Path)
    if ($full.StartsWith($base, [StringComparison]::OrdinalIgnoreCase)) { return $full.Substring($base.Length) }
    return $full
}

function Assert-NativeSource {
    if (-not [Environment]::Is64BitOperatingSystem -or [Environment]::OSVersion.Version.Major -lt 10) { throw 'Dieser Installer benoetigt Windows 10/11 (64 Bit).' }
    if (Test-Path -LiteralPath (Join-Path $script:DeinTunesRoot 'DeinTunes.exe') -PathType Leaf) { return }
    foreach ($relative in @('deintunes_native.py','native\requirements.txt','native\src\iopenpod\gui\app.py','native\LICENSE-iOpenPod')) {
        if (-not (Test-Path -LiteralPath (Join-Path $script:DeinTunesRoot $relative) -PathType Leaf)) { throw "Native Programmdatei fehlt: $relative" }
    }
}
