param(
    [ValidateSet('Ask','Portable','Existing','Standard','Bundled')][string]$PythonMode = 'Ask',
    [ValidateSet('Ask','Portable','Existing','Standard')][string]$FingerprintMode = 'Ask',
    [ValidateSet('Ask','Portable','Existing','Standard','Skip')][string]$MediaMode = 'Ask',
    [switch]$CheckOnly
)
. (Join-Path $PSScriptRoot 'windows_common.ps1')

function Install-PortablePython {
    $directory = Join-Path $script:DeinTunesRoot 'runtime\python'
    $exe = Join-Path $directory 'python.exe'
    if (-not (Get-PythonInfo $exe)) {
        $archive = Join-Path $script:DeinTunesRoot 'runtime\downloads\python-3.13.15-embed-amd64.zip'
        Get-VerifiedDownload 'https://www.python.org/ftp/python/3.13.15/python-3.13.15-embed-amd64.zip' $archive 'd1f04d990aee1253d8569e8e5104e30fa9f5fa830899f14843448872d936a2cf'
        Expand-VerifiedZip $archive $directory
        Remove-Item -LiteralPath $archive
    }
    # Relative paths instead of an absolute venv base: movable across PCs.
    $pthFiles = @(Get-ChildItem -LiteralPath $directory -Filter 'python*._pth')
    if ($pthFiles.Count -ne 1) { throw 'Portable Python-Pfadkonfiguration fehlt oder ist mehrdeutig.' }
    $stdlib = $pthFiles[0].BaseName + '.zip'
    @($stdlib, '.', '..\packages', '..\bootstrap\pip.whl', '..\..', 'import site') | Set-Content -LiteralPath $pthFiles[0].FullName -Encoding ASCII
    $pip = Join-Path $script:DeinTunesRoot 'runtime\bootstrap\pip.whl'
    Get-VerifiedDownload 'https://files.pythonhosted.org/packages/62/36/a3aed958d60531cb442b7ab4596cda7b3621cfb916f8ae1d6769795c7dc1/pip-26.2-py3-none-any.whl' $pip '931c303696af6fa3417112103b1cad26890e5a07eccb5b99783700e33f2b8aad'
    if (-not (Get-PythonInfo $exe)) { throw 'Portable Python-Laufzeit konnte nicht gestartet werden.' }
    return $exe
}

function Install-StandardPython {
    $exe = Join-Path $env:LOCALAPPDATA 'Programs\Python\Python313\python.exe'
    if (Get-PythonInfo $exe) { return $exe }
    $installer = Join-Path $script:DeinTunesRoot 'runtime\downloads\python-3.13.15-amd64.exe'
    Get-VerifiedDownload 'https://www.python.org/ftp/python/3.13.15/python-3.13.15-amd64.exe' $installer 'edec09c4853aeae9ac36efb8c9f95b6b8e2fee65eee56d9767a8b7c69c574403'
    $signature = Get-AuthenticodeSignature -LiteralPath $installer
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'Python Software Foundation') { throw 'Python-Installer besitzt keine gueltige PSF-Signatur.' }
    Write-Host 'Installiere Python fuer dieses Windows-Benutzerkonto im Standardverzeichnis ...'
    $process = Start-Process -FilePath $installer -ArgumentList @('/quiet','InstallAllUsers=0','Include_launcher=0','PrependPath=0','AssociateFiles=0','Shortcuts=0','Include_test=0','Include_doc=0','Include_tcltk=0','Include_pip=1') -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -notin @(0,3010)) { throw "Python-Installation fehlgeschlagen (Code $($process.ExitCode))." }
    if (-not (Get-PythonInfo $exe)) { throw 'Python ist noch nicht startbereit. Windows ggf. neu starten und Installer wiederholen.' }
    Remove-Item -LiteralPath $installer
    return $exe
}

function Install-MediaTools([string]$Mode) {
    $destination = if ($Mode -eq 'Portable') { Join-Path $script:DeinTunesRoot 'runtime\ffmpeg' } else { Join-Path $env:LOCALAPPDATA 'Programs\DeinTunes-Tools\ffmpeg' }
    if ((Test-MediaTool (Join-Path $destination 'bin\ffmpeg.exe')) -and (Test-MediaTool (Join-Path $destination 'bin\ffprobe.exe'))) { return $destination }
    $url = 'https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip'
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $checksum = (Invoke-WebRequest -UseBasicParsing "$url.sha256" -TimeoutSec 60).Content
    if ($checksum -notmatch '(?i)\b[0-9a-f]{64}\b') { throw 'Keine FFmpeg-Pruefsumme erhalten.' }
    $archive = Join-Path $script:DeinTunesRoot 'runtime\downloads\ffmpeg.zip'
    Get-VerifiedDownload $url $archive $Matches[0]
    $stage = Join-Path $script:DeinTunesRoot ('runtime\stage-' + [guid]::NewGuid().ToString('N'))
    try {
        Expand-VerifiedZip $archive $stage
        $bins = @(Get-ChildItem -LiteralPath $stage -Filter ffmpeg.exe -Recurse)
        if ($bins.Count -ne 1) { throw 'FFmpeg-Archivstruktur unerwartet.' }
        $source = Split-Path (Split-Path $bins[0].FullName)
        New-Item -ItemType Directory -Force -Path $destination | Out-Null
        New-Item -ItemType Directory -Force -Path (Join-Path $destination 'bin') | Out-Null
        foreach ($entry in Get-ChildItem -LiteralPath $source) {
            if ($entry.Name -ne 'bin') { Copy-Item -LiteralPath $entry.FullName -Destination $destination -Recurse -Force }
        }
        foreach ($name in @('ffmpeg.exe','ffprobe.exe')) {
            Copy-Item -LiteralPath (Join-Path $source "bin\$name") -Destination (Join-Path $destination 'bin') -Force
        }
        if (-not (Test-MediaTool (Join-Path $destination 'bin\ffmpeg.exe')) -or -not (Test-MediaTool (Join-Path $destination 'bin\ffprobe.exe'))) { throw 'FFmpeg/FFprobe konnten nicht gestartet werden.' }
        Remove-Item -LiteralPath $archive
    } finally {
        $allowed = [IO.Path]::GetFullPath((Join-Path $script:DeinTunesRoot 'runtime')).TrimEnd('\') + '\stage-'
        if ([IO.Path]::GetFullPath($stage).StartsWith($allowed, [StringComparison]::OrdinalIgnoreCase) -and (Test-Path -LiteralPath $stage)) { Remove-Item -LiteralPath $stage -Recurse -Force }
    }
    return $destination
}

function Install-FingerprintTool([string]$Mode) {
    $destination = if ($Mode -eq 'Portable') { Join-Path $script:DeinTunesRoot 'runtime\chromaprint' } else { Join-Path $env:LOCALAPPDATA 'Programs\DeinTunes-Tools\chromaprint' }
    $exe = Join-Path $destination 'fpcalc.exe'
    if (Test-MediaTool $exe) { return $exe }
    $archive = Join-Path $script:DeinTunesRoot 'runtime\downloads\chromaprint.zip'
    Get-VerifiedDownload 'https://github.com/acoustid/chromaprint/releases/download/v1.6.1/chromaprint-fpcalc-1.6.1-windows-x86_64.zip' $archive '735d6182b38e9f364b84ce6f4ccd682c75e2851de89735711d6b762d12b92a4e'
    $stage = Join-Path $script:DeinTunesRoot ('runtime\stage-' + [guid]::NewGuid().ToString('N'))
    try {
        Expand-VerifiedZip $archive $stage
        $binaries = @(Get-ChildItem -LiteralPath $stage -Filter fpcalc.exe -Recurse)
        if ($binaries.Count -ne 1) { throw 'Chromaprint-Archivstruktur unerwartet.' }
        New-Item -ItemType Directory -Force -Path $destination | Out-Null
        Copy-Item -Path (Join-Path (Split-Path $binaries[0].FullName) '*') -Destination $destination -Recurse -Force
        if (-not (Test-MediaTool $exe)) { throw 'Chromaprint konnte nicht gestartet werden.' }
        Remove-Item -LiteralPath $archive
    } finally {
        $allowed = [IO.Path]::GetFullPath((Join-Path $script:DeinTunesRoot 'runtime')).TrimEnd('\') + '\stage-'
        if ([IO.Path]::GetFullPath($stage).StartsWith($allowed, [StringComparison]::OrdinalIgnoreCase) -and (Test-Path -LiteralPath $stage)) { Remove-Item -LiteralPath $stage -Recurse -Force }
    }
    return $exe
}

try {
    Assert-NativeSource
    $bundledExe = Join-Path $script:DeinTunesRoot 'DeinTunes.exe'
    if (Test-Path -LiteralPath $bundledExe -PathType Leaf) { $PythonMode = 'Bundled' }
    elseif ($PythonMode -eq 'Bundled') { throw 'Gebundelte DeinTunes.exe fehlt.' }
    Write-Host "`nDeinTunes - Einrichtung`nProgrammordner: $script:DeinTunesRoot"
    $pythons = @(Find-Pythons)
    foreach ($python in $pythons) { Write-Host "Python $($python.version) gefunden: $($python.path)" }
    if (-not $pythons.Count) { Write-Host 'Kein zusaetzliches CPython 3.12/3.13 (64 Bit) ausserhalb der portablen Laufzeit gefunden.' }
    $tools = Find-MediaTools
    $fingerprint = Find-FingerprintTool
    if ($fingerprint) { Write-Host "Chromaprint gefunden: $fingerprint" } else { Write-Host 'Chromaprint fehlt (fuer iPod-Sync erforderlich).' }
    foreach ($name in @('ffmpeg','ffprobe')) {
        if ($tools.ContainsKey($name)) { Write-Host "$name gefunden: $($tools[$name])" } else { Write-Host "$name nicht gefunden (optional fuer Konvertierung/Video)." }
    }
    if ($PythonMode -eq 'Bundled') { Write-Host 'Python und Qt sind bereits schlank gebuendelt. Es wird kein weiteres Python installiert.' }
    else { Write-Host 'iOpenPod und Python-Pakete bleiben immer im DeinTunes-Ordner. Node.js wird nicht benoetigt.' }
    if ($CheckOnly) { exit 0 }
    $runtime = Join-Path $script:DeinTunesRoot 'runtime'
    New-Item -ItemType Directory -Force -Path $runtime | Out-Null
    $lock = [IO.File]::Open((Join-Path $runtime 'setup.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        if ($PythonMode -eq 'Bundled') {
            $pythonExe = $bundledExe
        } else {
        if ($PythonMode -eq 'Ask') {
            $choices = [ordered]@{ '1' = 'Portabel: eigenes Python im DeinTunes-Ordner (empfohlen)'; '2' = 'Python im Windows-Standardverzeichnis dieses Benutzers' }
            if ($pythons.Count) { $choices['3'] = 'Gefundenes Python weiterverwenden (nicht vollstaendig portabel)' }
            $answer = Read-Choice 'Wo soll Python bereitgestellt werden?' $choices '1'
            $PythonMode = @{ '1'='Portable'; '2'='Standard'; '3'='Existing' }[$answer]
        }
        if ($PythonMode -eq 'Portable') { $pythonExe = Install-PortablePython }
        else {
            if ($PythonMode -eq 'Standard') { $basePython = Install-StandardPython }
            else {
                if (-not $pythons.Count) { throw 'Kein kompatibles Python zum Weiterverwenden vorhanden.' }
                if ($pythons.Count -gt 1) {
                    $choices = [ordered]@{}
                    for ($i=0; $i -lt $pythons.Count; $i++) { $choices[[string]($i+1)] = $pythons[$i].path }
                    $basePython = $pythons[[int](Read-Choice 'Welche Python-Installation verwenden?' $choices '1') - 1].path
                } else { $basePython = $pythons[0].path }
            }
            $pythonExe = Join-Path $script:DeinTunesRoot '.venv\Scripts\python.exe'
            if (-not (Get-PythonInfo $pythonExe)) {
                if (Test-Path -LiteralPath (Join-Path $script:DeinTunesRoot '.venv')) { throw 'Vorhandene .venv ist defekt/inkompatibel. Bitte sichern und umbenennen oder portable Einrichtung waehlen.' }
                & $basePython -m venv (Join-Path $script:DeinTunesRoot '.venv')
                if ($LASTEXITCODE -ne 0) { throw 'Private Python-Umgebung konnte nicht angelegt werden.' }
            }
        }
        $arguments = @((Join-Path $PSScriptRoot 'install_native.py'))
        if ($PythonMode -eq 'Portable') { $arguments += @('--target', (Join-Path $runtime 'packages')) }
        & $pythonExe @arguments
        if ($LASTEXITCODE -ne 0) { throw 'Installation der privaten Pakete fehlgeschlagen. Installer erneut ausfuehren, um fortzusetzen.' }
        }
        if ($FingerprintMode -eq 'Ask') {
            $choices = [ordered]@{ '1'='Chromaprint portabel im DeinTunes-Ordner'; '2'='Im Standardverzeichnis dieses Benutzers installieren' }
            $default = if ($PythonMode -in @('Portable','Bundled')) { '1' } else { '2' }
            if ($fingerprint) { $choices['3']='Vorhandenes Chromaprint verwenden'; $default='3' }
            $answer = Read-Choice 'Audioerkennung fuer iPod-Sync (Chromaprint, ca. 2 MB Download)' $choices $default
            $FingerprintMode = @{ '1'='Portable'; '2'='Standard'; '3'='Existing' }[$answer]
        }
        if ($FingerprintMode -eq 'Existing') { if (-not $fingerprint) { throw 'Kein funktionierendes Chromaprint gefunden.' } }
        else { $fingerprint = Install-FingerprintTool $FingerprintMode }
        if ($MediaMode -eq 'Ask') {
            $choices = [ordered]@{ '1'='FFmpeg/FFprobe portabel im Ordner installieren (ca. 110 MB Download / 210 MB installiert)'; '2'='Im Standardverzeichnis dieses Benutzers installieren (gleicher Platzbedarf)'; '3'='Ueberspringen; ohne Video/Formatkonvertierung fortfahren' }
            $default = '3'
            if ($tools.ContainsKey('ffmpeg') -and $tools.ContainsKey('ffprobe')) { $choices['4']='Gefundene FFmpeg/FFprobe verwenden'; $default='4' }
            $answer = Read-Choice 'Optionale Medienwerkzeuge' $choices $default
            $MediaMode = @{ '1'='Portable'; '2'='Standard'; '3'='Skip'; '4'='Existing' }[$answer]
        }
        $mediaPaths = @()
        if ($MediaMode -in @('Portable','Standard')) { $mediaPaths = @((Join-Path (Install-MediaTools $MediaMode) 'bin')) }
        if ($MediaMode -eq 'Existing') {
            if (-not $tools.ContainsKey('ffmpeg') -or -not $tools.ContainsKey('ffprobe')) { throw 'FFmpeg und FFprobe sind nicht beide verfuegbar.' }
            $mediaPaths = @($tools.Values | ForEach-Object { Split-Path $_ } | Select-Object -Unique)
        }
        $config = [ordered]@{ version=1; pythonMode=$PythonMode; python=(ConvertTo-SavedPath $pythonExe); fingerprint=(ConvertTo-SavedPath $fingerprint); mediaMode=$MediaMode; mediaPaths=@($mediaPaths | ForEach-Object { ConvertTo-SavedPath $_ }); installedAt=[DateTime]::UtcNow.ToString('o') }
        $configName = 'installation-native.json'
        $configPath = Join-Path $runtime $configName
        $config | ConvertTo-Json | Set-Content -LiteralPath "$configPath.partial" -Encoding UTF8
        Move-Item -LiteralPath "$configPath.partial" -Destination $configPath -Force
        Write-Host "`nFertig. Starte die native Oberflaeche mit Start-DeinTunes.bat."
        $externalMedia = @($config.mediaPaths | Where-Object { [IO.Path]::IsPathRooted($_) })
        if ($PythonMode -in @('Portable','Bundled') -and -not [IO.Path]::IsPathRooted($config.fingerprint) -and -not $externalMedia.Count) { Write-Host 'Der gesamte Ordner kann auf einen kompatiblen Windows-PC verschoben werden.' }
        else { Write-Host 'Externe Laufzeiten werden verwendet. Nach einem PC-Wechsel Installieren.bat erneut ausfuehren.' }
    } finally { $lock.Dispose() }
} catch { Write-Host "`n[FEHLER] $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
