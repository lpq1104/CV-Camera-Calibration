param([string]$Image = '')
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$cmake = Join-Path $projectRoot '.local/cmake-3.28.6-windows-x86_64/bin/cmake.exe'
$opencvPrefix = Join-Path $projectRoot '.local/opencv-4.10.0-install'
$build = Join-Path $projectRoot 'build/environment-check'
if (-not (Test-Path -LiteralPath $cmake)) { throw 'Project CMake 3.28.6 is not installed.' }
if (-not (Test-Path -LiteralPath (Join-Path $opencvPrefix 'OpenCVConfig.cmake'))) {
    throw 'Project OpenCV 4.10.0 is not installed.'
}
if (-not $Image) { $Image = Join-Path $projectRoot 'data/cvbook/normal/0.jpg' }
$Image = (Resolve-Path -LiteralPath $Image).Path
& $cmake -S (Join-Path $PSScriptRoot 'environment-check') -B $build -G 'Visual Studio 17 2022' -A x64 "-DOpenCV_DIR=$opencvPrefix"
if ($LASTEXITCODE -ne 0) { throw 'Environment check configure failed.' }
& $cmake --build $build --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Environment check build failed.' }
$dll = Get-ChildItem -LiteralPath $opencvPrefix -Recurse -Filter opencv_core4100.dll | Select-Object -First 1
if (-not $dll) { throw 'OpenCV Release runtime DLL not found.' }
$savedPath = $env:PATH
try {
    $env:PATH = $dll.DirectoryName + [IO.Path]::PathSeparator + $savedPath
    Push-Location $build
    try {
        & (Join-Path $build 'Release/environment_check.exe') $Image
        if ($LASTEXITCODE -ne 0) { throw 'Environment runtime check failed.' }
        # The old environment fixture image is disposable after a successful run.
        $preview = Join-Path $build 'environment-corners.png'
        if (Test-Path -LiteralPath $preview) { Remove-Item -LiteralPath $preview -Force }
    } finally { Pop-Location }
} finally { $env:PATH = $savedPath }
