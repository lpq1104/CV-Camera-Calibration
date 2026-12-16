param([switch]$BuildOnly, [switch]$Test)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$cmake = Join-Path $root '.local/cmake-3.28.6-windows-x86_64/bin/cmake.exe'
$qt = Join-Path $root '.local/Qt/6.8.3/msvc2022_64'
$opencv = Join-Path $root '.local/opencv-4.10.0-install'
$build = Join-Path $root 'build/project'
& $cmake -S $root -B $build -G 'Visual Studio 17 2022' -A x64 "-DOpenCV_DIR=$opencv" "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { throw 'Project configure failed' }
& $cmake --build $build --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Project build failed' }
$savedPath = $env:PATH
$savedPlugins = $env:QT_QPA_PLATFORM_PLUGIN_PATH
try {
    $env:PATH = (Join-Path $qt 'bin') + ';' + (Join-Path $opencv 'x64/vc17/bin') + ';' + $savedPath
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $qt 'plugins/platforms'
    if ($Test) {
        & (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $build -C Release --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Project tests failed' }
    }
    if (-not $BuildOnly) {
        & (Join-Path $build 'Release/camera_calibration.exe')
        if ($LASTEXITCODE -ne 0) { throw "Application exited with code $LASTEXITCODE" }
    }
} finally {
    $env:PATH = $savedPath
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $savedPlugins
}
