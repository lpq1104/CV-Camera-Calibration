param([switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$cmake = Join-Path $root '.local/cmake-3.28.6-windows-x86_64/bin/cmake.exe'
$qt = Join-Path $root '.local/Qt/6.8.3/msvc2022_64'
$opencv = Join-Path $root '.local/opencv-4.10.0-install'
$build = Join-Path $root 'build/ui-demo'
if (-not (Test-Path (Join-Path $qt 'lib/cmake/Qt6/Qt6Config.cmake'))) {
    throw 'Qt 6.8.3 MSVC x64 is missing from .local/Qt/6.8.3/msvc2022_64'
}
& $cmake -S (Join-Path $root 'src/ui') -B $build -G 'Visual Studio 17 2022' -A x64 "-DOpenCV_DIR=$opencv" "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=OFF -DQT_SKIP_SETUP_DEPLOYMENT=ON
if ($LASTEXITCODE -ne 0) { throw 'UI configure failed' }
& $cmake --build $build --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'UI build failed' }
if (-not $BuildOnly) {
    $savedPath = $env:PATH
    $savedPluginPath = $env:QT_QPA_PLATFORM_PLUGIN_PATH
    try {
        $env:PATH = (Join-Path $qt 'bin') + ';' + (Join-Path $opencv 'x64/vc17/bin') + ';' + $savedPath
        $env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $qt 'plugins/platforms'
        & (Join-Path $build 'Release/camera_calibration_ui_demo.exe')
        if ($LASTEXITCODE -ne 0) { throw "UI exited with code $LASTEXITCODE" }
    } finally {
        $env:PATH = $savedPath
        $env:QT_QPA_PLATFORM_PLUGIN_PATH = $savedPluginPath
    }
}
