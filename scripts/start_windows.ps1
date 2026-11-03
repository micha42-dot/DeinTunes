param([switch]$CheckOnly, [switch]$Gui)
. (Join-Path $PSScriptRoot 'windows_common.ps1')
$runtimeLock = $null
try {
    Assert-NativeSource
    $bundledExe = Join-Path $script:DeinTunesRoot 'DeinTunes.exe'
    if (Test-Path -LiteralPath $bundledExe -PathType Leaf) {
        $runtime = Join-Path $script:DeinTunesRoot 'runtime'
        New-Item -ItemType Directory -Force -Path $runtime | Out-Null
        $runtimeLock = [IO.File]::Open((Join-Path $runtime 'setup.lock'), 'OpenOrCreate', 'ReadWrite', 'Read')
        $env:PODSYNC_NATIVE_DATA_DIR = Join-Path $runtime 'native-state'
        $configPath = Join-Path $runtime 'installation-native.json'
        if (Test-Path -LiteralPath $configPath) {
            $config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
            if ($config.fingerprint) {
                $fingerprint = Get-ConfiguredPath $config.fingerprint
                if (Test-Path -LiteralPath $fingerprint -PathType Leaf) {
                    $env:PODSYNC_FPCALC = $fingerprint
                    $env:PATH = (Split-Path $fingerprint) + ';' + $env:PATH
                }
            }
            foreach ($saved in $config.mediaPaths) {
                $path = Get-ConfiguredPath $saved
                if (Test-Path -LiteralPath $path -PathType Container) { $env:PATH = $path + ';' + $env:PATH }
            }
        }
        if ($CheckOnly) {
            $report = Join-Path $runtime 'bundle-check.json'
            $process = Start-Process -FilePath $bundledExe -ArgumentList @('--self-test', ('"' + $report + '"')) -WindowStyle Hidden -Wait -PassThru
            if ($process.ExitCode -ne 0) { throw "Laufzeitpruefung fehlgeschlagen. Details: $report" }
            Write-Host 'Gebundelte Installation startbereit; kein zusaetzliches Python erforderlich.'
            exit 0
        }
        # Missing optional sync tools must not block access to the PC library.
        $process = Start-Process -FilePath $bundledExe -WorkingDirectory $script:DeinTunesRoot -WindowStyle Normal -Wait -PassThru
        if ($Gui -and $process.ExitCode -ne 0) { throw 'DeinTunes wurde mit einem Fehler beendet. Diagnoseprotokolle liegen unter runtime\native-state\data\logs.' }
        exit $process.ExitCode
    }
    $configName = 'runtime\installation-native.json'
    $configPath = Join-Path $script:DeinTunesRoot $configName
    if (-not (Test-Path -LiteralPath $configPath)) {
        if ($CheckOnly) { throw 'DeinTunes ist noch nicht eingerichtet.' }
        $setupArgs = @('-NoLogo','-NoProfile','-ExecutionPolicy','Bypass','-File',(Join-Path $PSScriptRoot 'setup_windows.ps1'))
        if ($Gui) {
            # Setup asks interactive questions; only setup needs a visible console.
            $setupProcess = Start-Process powershell.exe -ArgumentList @('-NoLogo', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + (Join-Path $PSScriptRoot 'setup_windows.ps1') + '"')) -WindowStyle Normal -Wait -PassThru
            if ($setupProcess.ExitCode -ne 0) { throw 'Einrichtung nicht abgeschlossen.' }
        } else {
            & powershell.exe @setupArgs
            if ($LASTEXITCODE -ne 0) { throw 'Einrichtung nicht abgeschlossen.' }
        }
    }
    # Keep setup from changing packages while this launcher/backend uses them.
    $runtimeLock = [IO.File]::Open((Join-Path $script:DeinTunesRoot 'runtime\setup.lock'), 'OpenOrCreate', 'ReadWrite', 'Read')
    $config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
    if ($config.version -ne 1 -or $config.pythonMode -notin @('Portable','Existing','Standard')) { throw 'Unbekannte Installationskonfiguration.' }
    $python = Get-ConfiguredPath $config.python
    if (-not (Get-PythonInfo $python)) { throw 'Python ist nicht mehr verfuegbar. Installieren.bat erneut ausfuehren.' }
    # Keep iOpenPod fingerprints, settings and backups with the application.
    # These environment changes apply to this process and its children only.
    $env:PODSYNC_NATIVE_DATA_DIR = Join-Path $script:DeinTunesRoot 'runtime\native-state'
    $arguments = @((Join-Path $PSScriptRoot 'install_native.py'), '--check')
    if ($config.pythonMode -eq 'Portable') { $arguments += @('--target',(Join-Path $script:DeinTunesRoot 'runtime\packages')) }
    if ($Gui) {
        $startupLog = Join-Path $script:DeinTunesRoot 'runtime\startup.log'
        & $python @arguments *> $startupLog
        if ($LASTEXITCODE -ne 0) { throw "DeinTunes konnte nicht gestartet werden. Details: $startupLog" }
    } else { & $python @arguments }
    if ($LASTEXITCODE -ne 0) { throw 'Abhaengigkeiten fehlen oder passen nicht. Installieren.bat erneut ausfuehren.' }
    if (-not ($config.PSObject.Properties.Name -contains 'fingerprint')) { throw 'Chromaprint-Konfiguration fehlt. Installieren.bat erneut ausfuehren.' }
    $fingerprint = Get-ConfiguredPath $config.fingerprint
    if (-not (Test-MediaTool $fingerprint)) { throw 'Chromaprint fehlt oder ist defekt. Installieren.bat erneut ausfuehren.' }
    $env:PATH = (Split-Path $fingerprint) + ';' + $env:PATH
    $env:PODSYNC_FPCALC = $fingerprint
    $paths = @($config.mediaPaths | ForEach-Object { Get-ConfiguredPath $_ })
    foreach ($path in $paths) {
        if (-not (Test-Path -LiteralPath $path -PathType Container)) { throw 'Konfigurierte Medienwerkzeuge fehlen. Installieren.bat erneut ausfuehren.' }
    }
    if ($paths.Count) { $env:PATH = ($paths -join ';') + ';' + $env:PATH }
    if ($config.mediaMode -ne 'Skip') {
        $tools = Find-MediaTools
        if (-not $tools.ContainsKey('ffmpeg') -or -not $tools.ContainsKey('ffprobe')) { throw 'Medienwerkzeuge konnten nicht gestartet werden. Installieren.bat erneut ausfuehren.' }
    }
    if ($CheckOnly) { Write-Host 'Installation startbereit (ohne Downloads geprueft).'; exit 0 }
    Set-Location -LiteralPath $script:DeinTunesRoot
    $entry = 'deintunes_native.py'
    $arguments = @((Join-Path $script:DeinTunesRoot $entry))
    & $python @arguments
    exit $LASTEXITCODE
} catch {
    $failureMessage = $_.Exception.Message
    if ($Gui) {
        Add-Type -AssemblyName System.Windows.Forms
        [Windows.Forms.MessageBox]::Show($failureMessage, 'DeinTunes konnte nicht starten', 'OK', 'Error') | Out-Null
    } else { Write-Host "[FEHLER] $failureMessage" -ForegroundColor Red }
    exit 1
}
finally { if ($runtimeLock) { $runtimeLock.Dispose() } }
