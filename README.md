# Camera Calibration

A camera calibration tool built with C++17, OpenCV, and Qt Widgets, providing desktop and command-line interfaces with support for Windows and Linux.
https://cslinzhang.github.io/home/CV/Projects/camcalib.htm

## Features

- Standard pinhole and fisheye lens calibration, supporting checkerboards, symmetric circle grids, and asymmetric circle grids.
- Calibration target detection, subpixel corners, per-image reprojection errors, and camera/calibration target pose visualization.
- Comparison of original and undistorted images, with zooming, panning, and fisheye field-of-view adjustment.
- YAML parameter export, CSV error export, and JSON project saving and restoration.
- Preview, image capture, and image import for built-in and USB cameras on Windows.

The core algorithms do not depend on Qt and can be built and integrated independently.

## Building and Running

### Dependencies

| Dependency | Configuration |
|---|---|
| Compiler | C++17 support; MSVC 2022 on Windows, GCC or Clang on Linux |
| CMake | 3.28 or later |
| OpenCV | 4.10.0 by default; requires core, imgproc, imgcodecs, and calib3d |
| Qt | 6.8.3 by default; requires Widgets; optional when building only the algorithms |
| Python | 3.10 or later; required only for the Windows dependency download script |

CMake requires exact version matches for OpenCV and Qt. To use other installed versions, set `CAMCALIB_OPENCV_VERSION` and `CAMCALIB_QT_VERSION`, respectively; dependencies and the application should use compatible compilers and architectures.

### Windows

Install the Desktop development with C++ tools in Visual Studio 2022, OpenCV, and the Qt MSVC x64 kit. Replace the paths below with the actual installation locations and run the following commands from the repository root:

```powershell
cmake -S . -B build/windows -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR="C:/opencv/build" -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64" -DQT_SKIP_SETUP_DEPLOYMENT=ON
cmake --build build/windows --config Release --parallel 4
$env:PATH = "C:/Qt/6.8.3/msvc2022_64/bin;C:/opencv/build/x64/vc17/bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "C:/Qt/6.8.3/msvc2022_64/plugins/platforms"
.\build\windows\Release\camera_calibration.exe
```

You can also use the local dependency layout provided by the repository:

```text
.local/
  cmake-3.28.6-windows-x86_64/
  opencv-4.10.0-install/
  Qt/6.8.3/msvc2022_64/
```

`python tools/download-environment.py` downloads CMake and the OpenCV source code, and `tools/build-opencv.ps1` builds and installs OpenCV; Qt must be installed separately in the directory shown above. Download URLs and checksums are stored in `tools/environment-windows-lock.json`.

Once the dependencies are ready, build and launch with a single command:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-project.ps1
# Build and run tests only
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-project.ps1 -BuildOnly -Test
```

The script outputs to `build/windows/` by default. Use `-BuildDirectory` to specify another directory.

### Ubuntu / Linux

The following commands must be run in an Ubuntu / Linux Bash terminal and cannot be pasted directly into Windows PowerShell or CMD. Windows `sudo` in PowerShell and Linux `sudo` run in different environments; if you see "Sudo is disabled on this machine", switch terminals first. There is no need to enable Windows Sudo.

If you use WSL on Windows, first list the installed distributions in PowerShell and enter Ubuntu (use the distribution name shown in the list):

```powershell
wsl --list --verbose
wsl -d Ubuntu
```

After entering Ubuntu, use `cd` to switch to the repository root, then run the Bash commands below. Under the default WSL mount configuration, the Windows `D:\` drive corresponds to `/mnt/d/`; paths containing spaces must be quoted. If Ubuntu / WSL is not yet installed, follow the [Microsoft WSL installation instructions](https://learn.microsoft.com/windows/wsl/install) first. The Qt desktop interface requires an available graphical environment; for WSL requirements, see the [Linux GUI apps documentation](https://learn.microsoft.com/windows/wsl/tutorials/gui-apps).

If you only want to run the application natively on Windows, use the PowerShell commands in the previous section.

To use distribution-provided dependencies in Ubuntu / Linux Bash:

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config qt6-base-dev qt6-base-dev-tools libopencv-dev fonts-noto-cjk
CAMCALIB_USE_DISTRO_DEPS=1 bash tools/run-project-linux.sh --run
```

The script reads dependency versions through pkg-config and outputs to `build/linux/` by default. Replace `--run` with `--test` to run tests, or with `--build-only` to compile only. `CAMCALIB_BUILD_DIR` and `CAMCALIB_JOBS` control the output directory and parallel job count, respectively.

When installing fixed dependency versions yourself, use `tools/setup-linux.sh`, or specify their locations through standard CMake commands:

```bash
cmake -S . -B build/project -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR=/path/to/opencv-config -DCMAKE_PREFIX_PATH=/path/to/qt
cmake --build build/project --parallel 4
./build/project/camera_calibration
```

### Build Options

| CMake Option | Default | Purpose |
|---|---|---|
| `BUILD_TESTING` | `ON` | Build and register regression tests |
| `CAMCALIB_BUILD_DESKTOP` | `ON` | Build the Qt desktop application |
| `CAMCALIB_CORE_EXAMPLES` | `ON` | Build detection and calibration CLI examples |
| `CAMCALIB_BUILD_DEMO` | `ON` | Build mock data and related examples/tests |
| `CAMCALIB_BUILD_UI_DEMO` | `ON` | Build the standalone mock interface |

The mock program `camera_calibration_ui_demo` uses a fixed mock canvas and results for interface development; the production program `camera_calibration` calls the actual calibration algorithms.

## Usage

1. Import images taken with the same lens at the same resolution, or use **Add Images → From Camera** on Windows to capture and import images.
2. Select the lens model, calibration target type, and numbers of inner corner/circle center columns and rows, then enter the physical spacing and unit.
3. Run detection, check the point sets and image status, and select the images to use for calibration. For checkerboards, the row and column counts refer to inner corners.
4. Run calibration, inspect intrinsics, distortion parameters, per-image errors, and poses, and generate an undistorted preview.
5. Export parameters or errors, or save the project to reopen it later.

At least 3 valid views are required. Actual captures should cover different poses and image regions. The RMS from a single training run does not represent independent validation accuracy. Data at different resolutions should be calibrated separately.

Camera images are saved to `captures/` in the working directory by default; another location can be selected in the capture window. Capture preserves the original resolution output by the device; on Linux, use file import.

### Command Line and Standalone Algorithm Library

When Qt is not needed, build the core library and CLI independently:

```bash
cmake -S src/core -B build/core -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR=/path/to/opencv-config
cmake --build build/core --config Release --parallel 4
```

```text
calibration_detect_cli <9x6-image>
calibration_cli <pinhole|fisheye> <cols> <rows> <square-size> <mm|cm|m> <input-directory> <new-output-directory> [field-of-view:0..1] [low|high]
```

For example, in a standalone build on Linux:

```bash
./build/core/calibration_cli pinhole 9 6 21.4 mm data/pinhole output/pinhole
./build/core/calibration_cli fisheye 9 6 21.4 mm data/fisheye/captured output/fisheye 0.5 high
```

The corresponding Windows executables are located in `build/core/Release/`. Add the OpenCV DLL directory to `PATH` before running them. The CLI scans supported images directly within the input directory, without recursing into subdirectories. The output directory must not already exist; output includes undistorted PNG images and `summary.txt`.

## Directory Structure

```text
src/
  contracts/       Algorithm data types and Qt controller interfaces
  core/            Detection, calibration solving, and undistortion
  app/             State model, background controller, error evaluation, and file storage
  ui/              Qt desktop interface, image display, and camera capture
  mock/            Mock data
  Main.cpp         Production application entry point
resources/icons/   Interface icons
examples/          Examples of algorithm and mock data usage
tests/             Automated regression test source code
tools/             Build, dependency installation, and environment check scripts
data/              Captured calibration images
```

## Development Interfaces and File Formats

`calibration_core` exposes `ICalibrationEngine` through `src/contracts/CalibrationContracts.hpp`; use `makeCalibrationEngine()` to create an instance. `detect()`, `calibrate()`, and `undistort()` execute synchronously, returning results or `OperationError` through `Outcome<T>`, without modifying inputs or reading/writing files.

- Image coordinates use original image pixels, with the origin at the top-left, x pointing right, and y pointing down; object points are generated row by row in detection order.
- Square/circle spacing supports mm, cm, and m; the algorithms convert all values to millimeters. Extrinsics represent the transformation from the calibration target to the camera: `X_camera = R * X_board + t`.
- `K` is a 3×3 double-precision intrinsic matrix; the standard model uses `D=[k1,k2,p1,p2,k3]`, and the fisheye model uses `D=[k1,k2,k3,k4]`. Each must be used with its corresponding model API.
- Reprojection RMS is the root mean square of the Euclidean distances over all 2D points, in px; the overall error is aggregated by point count rather than calculated as a direct average of per-image RMS values.
- Undistortion preserves image dimensions and returns an independent buffer and output intrinsics `newK`; the field-of-view parameters pinhole alpha and fisheye balance have their respective model-specific meanings.

In the desktop layer, `ProjectModel` manages input and result states, `CalibrationController` schedules background tasks, and `MainWindow` sends requests through `ControllerContract` and consumes read-only snapshots. Task IDs and input revision numbers are used to discard stale callbacks; GUI updates are performed on the main thread.

| File | Purpose |
|---|---|
| YAML | OpenCV-format intrinsics, distortion, poses, observed points, reprojected points, and errors; can be read independently |
| CSV | Per-image errors, with columns `image_id,file_name,path_utf8,model,point_count,rms_px` |
| `.camcalib.json` | Project configuration, image references, detection cache, and valid calibration results |

Project files do not embed original images. Image paths are saved relative to the project file whenever possible; preserve the directory relationships when moving a project. Image contents and caches are validated during restoration, and input changes invalidate the corresponding caches or results. YAML is read to inspect parameters, while JSON projects are used to restore complete sessions. Field definitions are governed by `CalibrationSerializer` and `ProjectRepository`.

## Testing and Code Formatting

```bash
# Single-configuration generators (Ninja / Makefiles)
ctest --test-dir build/project --output-on-failure
# Visual Studio multi-configuration generator
ctest --test-dir build/windows -C Release --output-on-failure
```

`tests/core/` covers detection, calibration for both models, undistortion, mock data, and CLI workflows; `tests/app/` covers project state, parameter/project storage, background UI workflows, and camera file operations. Algorithm tests use synthetic data and do not depend on a physical camera; interface tests use the Qt offscreen platform.
