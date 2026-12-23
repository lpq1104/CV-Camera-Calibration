#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
prefix="${CAMCALIB_LINUX_ROOT:-$HOME/.local/share/camcalib}"
build="${CAMCALIB_BUILD_DIR:-$root/build/linux}"
mode="${1:---run}"
case "$mode" in --run|--test|--build-only) ;; *) echo 'Usage: run-project-linux.sh [--run|--test|--build-only]' >&2; exit 2;; esac
if [[ "${CAMCALIB_USE_DISTRO_DEPS:-0}" == 1 ]]; then
    dependency_args=("-DCAMCALIB_OPENCV_VERSION=$(pkg-config --modversion opencv4)" "-DCAMCALIB_QT_VERSION=$(pkg-config --modversion Qt6Core)")
else
    if [[ ! -f "$prefix/opencv-4.10.0/lib/cmake/opencv4/OpenCVConfig.cmake" || ! -f "$prefix/qt-6.8.3/lib/cmake/Qt6/Qt6Config.cmake" ]]; then
        echo 'Fixed dependencies missing; install them first or set CAMCALIB_USE_DISTRO_DEPS=1 for the validated Ubuntu package mode.' >&2
        exit 1
    fi
    dependency_args=("-DCAMCALIB_OPENCV_VERSION=4.10.0" "-DCAMCALIB_QT_VERSION=6.8.3" "-DOpenCV_DIR=$prefix/opencv-4.10.0/lib/cmake/opencv4" "-DCMAKE_PREFIX_PATH=$prefix/qt-6.8.3")
fi
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release "${dependency_args[@]}" -DBUILD_TESTING=ON
cmake --build "$build" --parallel "${CAMCALIB_JOBS:-4}"
if [[ "${CAMCALIB_USE_DISTRO_DEPS:-0}" != 1 ]]; then
    export LD_LIBRARY_PATH="$prefix/opencv-4.10.0/lib:$prefix/qt-6.8.3/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
if [[ "$mode" == --test ]]; then ctest --test-dir "$build" --output-on-failure; fi
if [[ "$mode" == --run ]]; then exec "$build/camera_calibration"; fi
