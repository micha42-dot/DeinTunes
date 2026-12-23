param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release', [switch]$Deploy,
      [string]$BuildPath = '')
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
# The private development environment carries python, cmake, ctest and ninja; a CI runner
# has them on PATH instead. Both routes run the same steps.
function Resolve-Tool([string]$Name) {
    $private = Join-Path $projectRoot ".venv\Scripts\$Name.exe"
    if (Test-Path -LiteralPath $private) { return $private }
    # Hosted runners can have several Python installations. Follow PATH order.
    $command = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    throw "$Name is missing (neither .venv nor PATH provides it)"
}
$pythonPath = Resolve-Tool 'python'
& $pythonPath (Join-Path $PSScriptRoot 'setup_cpp_qt.py')
if ($LASTEXITCODE -ne 0) { throw 'Private Qt SDK is missing or incomplete' }
& $pythonPath (Join-Path $PSScriptRoot 'generate_cpp_authoring.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ authoring defaults differ from the Python reference' }
$sdkRoot = Join-Path $projectRoot 'cpp\.cache\qt-sdk\sdk'
$qtRoot = Join-Path $sdkRoot '6.11.3\mingw_64'
$compilerRoot = Join-Path $sdkRoot 'Tools\mingw1310_64\bin'
$cmakePath = Resolve-Tool 'cmake'
$ctestPath = Resolve-Tool 'ctest'
$ninjaPath = Resolve-Tool 'ninja'
if ($BuildPath) { $buildPath = [IO.Path]::GetFullPath((Join-Path $projectRoot $BuildPath)) }
else { $buildPath = Join-Path $projectRoot "cpp\build-Qt-$Configuration" }
$originalPath = $env:PATH
try {
    $env:PATH = "$compilerRoot;$qtRoot\bin;$originalPath"
    & $cmakePath -S (Join-Path $projectRoot 'cpp') -B $buildPath -G Ninja "-DCMAKE_BUILD_TYPE=$Configuration" "-DCMAKE_CXX_COMPILER=$compilerRoot\g++.exe" "-DCMAKE_C_COMPILER=$compilerRoot\gcc.exe" "-DCMAKE_MAKE_PROGRAM=$ninjaPath" "-DCMAKE_PREFIX_PATH=$qtRoot" -DDEINTUNES_BUILD_DESKTOP=ON
    if ($LASTEXITCODE -ne 0) { throw 'Qt desktop configuration failed' }
    & $cmakePath --build $buildPath --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Qt desktop build failed' }
    # A stale deployment is invisible otherwise: the starter used to run app\DeinTunes.exe
    # while the fresh binary sat next to the build.
    $builtExe = Join-Path $buildPath 'deintunes-desktop.exe'
    $deployedExe = Join-Path $buildPath 'app\DeinTunes.exe'
    if (-not $Deploy -and (Test-Path -LiteralPath $deployedExe) -and (Test-Path -LiteralPath $builtExe) -and
        ((Get-Item -LiteralPath $deployedExe).LastWriteTime -lt (Get-Item -LiteralPath $builtExe).LastWriteTime)) {
        Write-Warning "Die Testkopie $deployedExe ist älter als dieser Build; mit -Deploy aktualisieren."
    }
    foreach ($dllName in @('libstdc++-6.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll')) {
        Copy-Item -LiteralPath (Join-Path $compilerRoot $dllName) -Destination $buildPath -Force
    }
    & $ctestPath --test-dir $buildPath -C $Configuration --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Qt desktop tests failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\host_index_parity.py') --executable (Join-Path $buildPath 'host-index-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ PC-index compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\host_import_parity.py') --executable (Join-Path $buildPath 'host-import-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ PC-index import compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\podcast_feed_parity.py') --executable (Join-Path $buildPath 'podcast-feed-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ podcast feed compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\subscription_import_parity.py') --executable (Join-Path $buildPath 'subscription-import-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ subscription import compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\podcast_store_parity.py') --executable (Join-Path $buildPath 'podcast-store-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ podcast subscription store compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\playlist_file_parity.py') --executable (Join-Path $buildPath 'playlist-file-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ playlist file compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\playback_store_parity.py') --executable (Join-Path $buildPath 'playback-store-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ playback journal compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\playcounts_parity.py') --executable (Join-Path $buildPath 'playcounts-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ play count compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\device_models_parity.py') --executable (Join-Path $buildPath 'device-models-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ device model compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\device_integrity_parity.py') --executable (Join-Path $buildPath 'device-integrity-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ device integrity compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\artwork_shard_parity.py') --executable (Join-Path $buildPath 'artwork-addition-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ artwork shard compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\podcast_fetch_parity.py') --executable (Join-Path $buildPath 'podcast-fetch-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ podcast feed retrieval compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\podcast_download_parity.py') --executable (Join-Path $buildPath 'podcast-download-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ podcast download compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\podcast_sync_parity.py') --executable (Join-Path $buildPath 'podcast-sync-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ podcast reconciliation compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\podcast_plan_parity.py') --executable (Join-Path $buildPath 'podcast-plan-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ podcast slot planning compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\device_prefs_parity.py') --executable (Join-Path $buildPath 'device-prefs-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ iTunes preference compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\photo_database_parity.py') --executable (Join-Path $buildPath 'photo-database-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ photo database compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\photo_thumbs_parity.py') --executable (Join-Path $buildPath 'photo-thumbs-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ photo thumbnail compatibility failed' }
    & $pythonPath (Join-Path $projectRoot 'cpp\tests\playlist_store_parity.py') --executable (Join-Path $buildPath 'playlist-store-tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Python/C++ local playlist store compatibility failed' }
    if ($Deploy) {
        $appPath = Join-Path $buildPath 'app'
        $resolvedApp = [IO.Path]::GetFullPath($appPath)
        if (-not $resolvedApp.StartsWith(([IO.Path]::GetFullPath($projectRoot) + '\'), [StringComparison]::OrdinalIgnoreCase) -or (Split-Path -Leaf $resolvedApp) -ne 'app') { throw 'Deployment target is outside the project build directory' }
        $checkedParent = Get-Item -LiteralPath $buildPath -Force
        while ($checkedParent.FullName.Length -ge $projectRoot.Length) {
            if ($checkedParent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Deployment parent must not be a link' }
            if ($checkedParent.FullName -eq $projectRoot) { break }
            $checkedParent = $checkedParent.Parent
        }
        if (Test-Path -LiteralPath $resolvedApp) {
            if ((Get-Item -LiteralPath $resolvedApp -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Deployment target must not be a link' }
            Remove-Item -LiteralPath $resolvedApp -Recurse -Force
        }
        New-Item -ItemType Directory -Path $appPath -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $buildPath 'deintunes-desktop.exe') -Destination (Join-Path $appPath 'DeinTunes.exe') -Force
        & (Join-Path $qtRoot 'bin\windeployqt.exe') --release --no-translations --skip-plugin-types generic,networkinformation,sqldrivers --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --no-compiler-runtime (Join-Path $appPath 'DeinTunes.exe')
        if ($LASTEXITCODE -ne 0) { throw 'Qt desktop deployment failed' }
        $sqlPlugins = Join-Path $appPath 'sqldrivers'
        New-Item -ItemType Directory -Path $sqlPlugins -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $qtRoot 'plugins\sqldrivers\qsqlite.dll') -Destination $sqlPlugins -Force
        foreach ($dllName in @('libstdc++-6.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll')) {
            Copy-Item -LiteralPath (Join-Path $compilerRoot $dllName) -Destination $appPath -Force
        }
        $translationsPath = Join-Path $appPath 'translations'
        New-Item -ItemType Directory -Path $translationsPath -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $qtRoot 'translations\qtbase_de.qm') -Destination $translationsPath -Force
        "[Paths]`nPlugins=." | Set-Content -LiteralPath (Join-Path $appPath 'qt.conf') -Encoding ASCII
        Copy-Item -LiteralPath (Join-Path $projectRoot 'LICENSE') -Destination (Join-Path $appPath 'LICENSE-DeinTunes.txt') -Force
        Copy-Item -LiteralPath (Join-Path $projectRoot 'native\LICENSE-iOpenPod') -Destination (Join-Path $appPath 'LICENSE-iOpenPod.txt') -Force
        Copy-Item -LiteralPath (Join-Path $projectRoot 'cpp\resources\licenses') -Destination (Join-Path $appPath 'licenses') -Recurse -Force
        Copy-Item -LiteralPath (Join-Path $projectRoot 'cpp\vendor\zlib\LICENSE') -Destination (Join-Path $appPath 'licenses\zlib.txt') -Force
        & $pythonPath (Join-Path $PSScriptRoot 'check_cpp_desktop_runtime.py') --build-dir $buildPath
        if ($LASTEXITCODE -ne 0) { throw 'Standalone C++ runtime verification failed' }
        Write-Output (Join-Path $appPath 'DeinTunes.exe')
    }
} finally { $env:PATH = $originalPath }
