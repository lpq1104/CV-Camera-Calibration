#!/usr/bin/env bash
set -euo pipefail
# System prerequisites are documented separately; no sudo or system changes here.
prefix="${CAMCALIB_LINUX_ROOT:-$HOME/.local/share/camcalib}"
jobs="${CAMCALIB_JOBS:-4}"
mkdir -p "$prefix/downloads" "$prefix/src" "$prefix/build"
fetch() {
    local url="$1" dest="$2"
    if [[ ! -s "$dest" ]]; then
        curl --fail --location --retry 3 --connect-timeout 30 "$url" -o "$dest.partial"
        mv "$dest.partial" "$dest"
    fi
}
if [[ ! -f "$prefix/opencv-4.10.0/lib/cmake/opencv4/OpenCVConfig.cmake" ]]; then
    fetch https://github.com/opencv/opencv/archive/refs/tags/4.10.0.tar.gz "$prefix/downloads/opencv-4.10.0.tar.gz"
    tar -xf "$prefix/downloads/opencv-4.10.0.tar.gz" -C "$prefix/src"
    cmake -S "$prefix/src/opencv-4.10.0" -B "$prefix/build/opencv" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix/opencv-4.10.0" \
        -DBUILD_LIST=core,imgproc,imgcodecs,calib3d -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF \
        -DBUILD_EXAMPLES=OFF -DBUILD_opencv_python3=OFF -DWITH_IPP=OFF -DWITH_OPENEXR=OFF \
        -DWITH_ITT=OFF -DWITH_OPENCL=OFF -DWITH_FFMPEG=OFF -DWITH_GSTREAMER=OFF
    cmake --build "$prefix/build/opencv" --parallel "$jobs"
    cmake --install "$prefix/build/opencv"
fi
if [[ ! -f "$prefix/qt-6.8.3/lib/cmake/Qt6/Qt6Config.cmake" ]]; then
    fetch https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/qtbase-everywhere-src-6.8.3.tar.xz "$prefix/downloads/qtbase-6.8.3.tar.xz"
    tar -xf "$prefix/downloads/qtbase-6.8.3.tar.xz" -C "$prefix/src"
    cmake -S "$prefix/src/qtbase-everywhere-src-6.8.3" -B "$prefix/build/qt" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix/qt-6.8.3" \
        -DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_BENCHMARKS=OFF \
        -DFEATURE_xcb=ON -DFEATURE_opengl=ON
    cmake --build "$prefix/build/qt" --parallel "$jobs"
    cmake --install "$prefix/build/qt"
fi
sha256sum "$prefix"/downloads/*gz "$prefix"/downloads/*xz
printf 'Linux dependencies installed in %s\n' "$prefix"
