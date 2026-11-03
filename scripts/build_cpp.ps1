param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release', [switch]$Fresh)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$pythonPath = Join-Path $projectRoot '.venv\Scripts\python.exe'
$cmakePath = Join-Path $projectRoot '.venv\Scripts\cmake.exe'
$ctestPath = Join-Path $projectRoot '.venv\Scripts\ctest.exe'
$ninjaPath = Join-Path $projectRoot '.venv\Scripts\ninja.exe'
$compilerPath = Join-Path $projectRoot '.venv\Lib\site-packages\ziglang\zig.exe'
foreach ($toolPath in @($pythonPath, $cmakePath, $ctestPath, $ninjaPath, $compilerPath)) {
    if (-not (Test-Path -LiteralPath $toolPath -PathType Leaf)) { throw 'Install cpp/requirements-build.txt in the private .venv first.' }
}
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $projectRoot 'cpp\.cache\zig'
& $pythonPath (Join-Path $projectRoot 'scripts/generate_cpp_fields.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ field layouts differ from the Python reference' }
& $pythonPath (Join-Path $PSScriptRoot 'generate_cpp_authoring.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ authoring defaults differ from the Python reference' }
& $pythonPath (Join-Path $projectRoot 'scripts/generate_cpp_hash58.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ HASH58 constants differ from the Python reference' }
& $pythonPath (Join-Path $projectRoot 'scripts/generate_cpp_hash72.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ HASH72 constants differ from the Python reference' }
& $pythonPath (Join-Path $projectRoot 'scripts/generate_cpp_timezones.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ timezone tables differ from the reference inputs' }
& $pythonPath (Join-Path $projectRoot 'scripts/generate_cpp_unicode.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ Unicode sort tables differ from the reference inputs' }
& $pythonPath (Join-Path $projectRoot 'scripts/generate_cpp_ithmb_formats.py') --check
if ($LASTEXITCODE -ne 0) { throw 'C++ ITHMB formats differ from the reference registry' }
& $pythonPath (Join-Path $projectRoot 'scripts/vendor_cpp_zlib.py')
if ($LASTEXITCODE -ne 0) { throw 'Vendored zlib differs from its pinned source manifest' }
$buildPath = Join-Path $projectRoot "cpp\build-$Configuration"
$configureArgs = @('-S', (Join-Path $projectRoot 'cpp'), '-B', $buildPath, '-G', 'Ninja', "-DCMAKE_BUILD_TYPE=$Configuration", "-DCMAKE_CXX_COMPILER=$compilerPath", '-DCMAKE_CXX_COMPILER_ARG1=c++', "-DCMAKE_C_COMPILER=$compilerPath", '-DCMAKE_C_COMPILER_ARG1=cc', "-DCMAKE_MAKE_PROGRAM=$ninjaPath")
if ($Fresh) { $configureArgs += '--fresh' }
& $cmakePath @configureArgs
if ($LASTEXITCODE -ne 0) { throw 'C++ configuration failed' }
& $cmakePath --build $buildPath --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'C++ build failed' }
& $ctestPath --test-dir $buildPath -C $Configuration --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'C++ tests failed' }
