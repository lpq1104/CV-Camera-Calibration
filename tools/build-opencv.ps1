# Requires the project-local CMake and extracted official OpenCV 4.10.0 source.
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$cmake = Join-Path $projectRoot '.local/cmake-3.28.6-windows-x86_64/bin/cmake.exe'
$source = Join-Path $projectRoot '.local/opencv-4.10.0'
$build = Join-Path $projectRoot 'build/dependencies/opencv-4.10.0'
$prefix = Join-Path $projectRoot '.local/opencv-4.10.0-install'
$options = @(
    '-DBUILD_LIST=core,imgproc,imgcodecs,calib3d',
    '-DBUILD_SHARED_LIBS=ON', '-DBUILD_WITH_STATIC_CRT=OFF',
    '-DBUILD_TESTS=OFF', '-DBUILD_PERF_TESTS=OFF', '-DBUILD_EXAMPLES=OFF',
    '-DBUILD_opencv_apps=OFF', '-DBUILD_JAVA=OFF',
    '-DBUILD_opencv_python2=OFF', '-DBUILD_opencv_python3=OFF',
    '-DWITH_IPP=OFF', '-DWITH_ITT=OFF', '-DWITH_OPENCL=OFF',
    '-DWITH_FFMPEG=OFF', '-DWITH_MSMF=OFF', '-DWITH_VTK=OFF', '-DWITH_QT=OFF',
    '-DWITH_OPENEXR=OFF', '-DWITH_JASPER=OFF', '-DWITH_TIFF=OFF',
    '-DWITH_WEBP=OFF', '-DWITH_PROTOBUF=OFF', '-DCPU_DISPATCH=',
    '-DOPENCV_ENABLE_NONFREE=OFF', '-DCMAKE_POLICY_DEFAULT_CMP0091=NEW',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>DLL',
    '-DOPENCV_VCSVERSION=4.10.0-source-archive'
)
& $cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_INSTALL_PREFIX=$prefix" @options
if ($LASTEXITCODE -ne 0) { throw 'OpenCV configure failed.' }
& $cmake --build $build --config Release --parallel 2 -- /p:CL_MPCount=2
if ($LASTEXITCODE -ne 0) { throw 'OpenCV build failed.' }
& $cmake --install $build --config Release
if ($LASTEXITCODE -ne 0) { throw 'OpenCV install failed.' }
