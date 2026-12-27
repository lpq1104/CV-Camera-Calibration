# Camera Calibration

基于 C++17、OpenCV 和 Qt Widgets 的相机标定工具，提供桌面界面与命令行入口，支持 Windows 和 Linux。
https://cslinzhang.github.io/home/CV/Projects/camcalib.htm

## 功能

- 普通针孔与鱼眼镜头标定，支持棋盘格、对称圆点阵列和非对称圆点阵列。
- 标定板检测、亚像素角点、逐图重投影误差与相机/标定板姿态可视化。
- 原图与去畸变结果对比，支持缩放、平移和鱼眼视场调整。
- YAML 参数、CSV 误差导出，以及 JSON 项目保存与恢复。
- Windows 内置及 USB 摄像头预览、拍照和图片导入。

核心算法不依赖 Qt，可单独编译和集成。

## 构建与运行

### 依赖

| 依赖 | 配置 |
|---|---|
| 编译器 | 支持 C++17；Windows 使用 MSVC 2022，Linux 使用 GCC 或 Clang |
| CMake | 3.28 或更新版本 |
| OpenCV | 默认 4.10.0，需 core、imgproc、imgcodecs、calib3d |
| Qt | 默认 6.8.3，需 Widgets；仅构建算法时可省略 |
| Python | 3.10 或更新版本，仅 Windows 依赖下载脚本需要 |

CMake 对 OpenCV 和 Qt 使用精确版本匹配。使用其他已安装版本时，分别设置 `CAMCALIB_OPENCV_VERSION` 和 `CAMCALIB_QT_VERSION`；依赖与应用应使用兼容的编译器和架构。

### Windows

安装 Visual Studio 2022 的 C++ 桌面开发工具、OpenCV 和 Qt MSVC x64 套件。将以下路径替换为实际安装位置，在仓库根目录执行：

```powershell
cmake -S . -B build/windows -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR="C:/opencv/build" -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64" -DQT_SKIP_SETUP_DEPLOYMENT=ON
cmake --build build/windows --config Release --parallel 4
$env:PATH = "C:/Qt/6.8.3/msvc2022_64/bin;C:/opencv/build/x64/vc17/bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "C:/Qt/6.8.3/msvc2022_64/plugins/platforms"
.\build\windows\Release\camera_calibration.exe
```

也可使用仓库提供的本地依赖布局：

```text
.local/
  cmake-3.28.6-windows-x86_64/
  opencv-4.10.0-install/
  Qt/6.8.3/msvc2022_64/
```

`python tools/download-environment.py` 下载 CMake 和 OpenCV 源码，`tools/build-opencv.ps1` 编译安装 OpenCV；Qt 需另行安装到上述目录。下载地址和校验值保存在 `tools/environment-windows-lock.json`。

依赖就绪后，一条命令构建并启动：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-project.ps1
# 仅构建并运行测试
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-project.ps1 -BuildOnly -Test
```

脚本默认输出到 `build/windows/`，可通过 `-BuildDirectory` 指定其他目录。

### Ubuntu / Linux

以下命令必须在 Ubuntu / Linux 的 Bash 终端中执行，不能直接粘贴到 Windows PowerShell 或 CMD。PowerShell 中的 Windows `sudo` 和 Linux 的 `sudo` 属于不同环境；出现“已在此计算机上禁用 Sudo”时，应先切换终端，无需启用 Windows Sudo。

如果在 Windows 上使用 WSL，先在 PowerShell 中查看已安装的发行版并进入 Ubuntu（发行版名称以列表为准）：

```powershell
wsl --list --verbose
wsl -d Ubuntu
```

进入 Ubuntu 后，先用 `cd` 切换到仓库根目录，再执行下方 Bash 命令。Windows 的 `D:\` 盘在默认 WSL 挂载配置下对应 `/mnt/d/`；包含空格的路径需加引号。若尚未安装 Ubuntu / WSL，请先按 [Microsoft WSL 安装说明](https://learn.microsoft.com/windows/wsl/install) 安装。Qt 桌面界面需要可用的图形环境，WSL 的要求参见 [Linux GUI 应用说明](https://learn.microsoft.com/windows/wsl/tutorials/gui-apps)。

如果只想在 Windows 本机运行，请使用上一节的 PowerShell 命令。

在 Ubuntu / Linux 的 Bash 中使用发行版依赖：

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config qt6-base-dev qt6-base-dev-tools libopencv-dev fonts-noto-cjk
CAMCALIB_USE_DISTRO_DEPS=1 bash tools/run-project-linux.sh --run
```

脚本通过 pkg-config 读取依赖版本，默认输出到 `build/linux/`。将 `--run` 替换为 `--test` 可运行测试，替换为 `--build-only` 可只编译。`CAMCALIB_BUILD_DIR` 和 `CAMCALIB_JOBS` 分别控制输出目录与并行数。

自行安装固定版本依赖时，可使用 `tools/setup-linux.sh`，或通过标准 CMake 命令指定位置：

```bash
cmake -S . -B build/project -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR=/path/to/opencv-config -DCMAKE_PREFIX_PATH=/path/to/qt
cmake --build build/project --parallel 4
./build/project/camera_calibration
```

### 构建选项

| CMake 选项 | 默认值 | 用途 |
|---|---|---|
| `BUILD_TESTING` | `ON` | 构建并注册回归测试 |
| `CAMCALIB_BUILD_DESKTOP` | `ON` | 构建 Qt 桌面应用 |
| `CAMCALIB_CORE_EXAMPLES` | `ON` | 构建检测与标定 CLI 示例 |
| `CAMCALIB_BUILD_DEMO` | `ON` | 构建模拟数据及相关示例/测试 |
| `CAMCALIB_BUILD_UI_DEMO` | `ON` | 构建独立模拟界面 |

模拟程序 `camera_calibration_ui_demo` 使用固定模拟画布和结果，供界面开发使用；正式程序 `camera_calibration` 调用真实标定算法。

## 使用方法

1. 导入同一镜头、同一分辨率的图片，或在 Windows 使用 **Add Images → From Camera** 拍摄并导入。
2. 选择镜头模型、标定板类型、内角点/圆心列数与行数，填写物理间距和单位。
3. 运行检测，检查点集与图片状态，选择参与标定的图片。棋盘格的行列数指内角点数。
4. 运行标定，查看内参、畸变参数、逐图误差与姿态，生成去畸变预览。
5. 导出参数或误差，或保存项目以便重新打开。

至少需要 2 张不同姿态的有效视图；两张是最低输入数量，实际采集建议使用更多视图并覆盖不同姿态和图像区域。单次训练 RMS 不能代表独立验证精度。不同分辨率的数据应分别标定。

摄像头照片默认保存在工作目录的 `captures/`，也可在采集窗口选择其他位置。采集保持设备输出的原始分辨率；Linux 使用文件导入。

### 命令行与独立算法库

无需 Qt 时，可独立构建核心库及 CLI：

```bash
cmake -S src/core -B build/core -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR=/path/to/opencv-config
cmake --build build/core --config Release --parallel 4
```

```text
calibration_detect_cli <9x6-image>
calibration_cli <pinhole|fisheye> <cols> <rows> <square-size> <mm|cm|m> <input-directory> <new-output-directory> [field-of-view:0..1] [low|high]
```

例如在 Linux 的独立构建中：

```bash
./build/core/calibration_cli pinhole 9 6 21.4 mm data/pinhole output/pinhole
./build/core/calibration_cli fisheye 9 6 21.4 mm data/fisheye/captured output/fisheye 0.5 high
```

Windows 对应程序位于 `build/core/Release/`，运行前需将 OpenCV DLL 目录加入 `PATH`。CLI 扫描输入目录第一层的支持图片，输出目录必须尚不存在；输出包含去畸变 PNG 和 `summary.txt`。

## 目录结构

```text
src/
  contracts/       算法数据类型与 Qt 控制器接口
  core/            检测、标定求解和去畸变
  app/             状态模型、后台控制器、误差评估和文件存储
  ui/              Qt 桌面界面、图像显示与摄像头采集
  mock/            模拟数据
  Main.cpp         正式应用入口
resources/icons/   界面图标
examples/          算法与模拟数据调用示例
tests/             自动化回归测试源码
tools/             构建、依赖安装与环境检查脚本
data/              拍摄的标定图片
```

## 开发接口与文件格式

`calibration_core` 通过 `src/contracts/CalibrationContracts.hpp` 暴露 `ICalibrationEngine`，使用 `makeCalibrationEngine()` 创建实例。`detect()`、`calibrate()`、`undistort()` 同步执行，以 `Outcome<T>` 返回结果或 `OperationError`，不修改输入、不读写文件。

- 图像坐标使用原图像素，左上为原点，x 向右、y 向下；物点按检测顺序逐行生成。
- 方格/圆点间距支持 mm、cm、m；算法统一换算为毫米，外参表示标定板到相机的变换 `X_camera = R * X_board + t`。
- `K` 为 3×3 double 内参矩阵；普通模型 `D=[k1,k2,p1,p2,k3]`，鱼眼 `D=[k1,k2,k3,k4]`，需配套使用对应模型 API。
- 重投影 RMS 为全部二维点平方距离的均方根，单位 px；总体误差按点数汇总，不直接平均逐图 RMS。
- 去畸变保持图像尺寸，返回独立缓冲和输出内参 `newK`；视场参数的 pinhole alpha 与 fisheye balance 具有各自的模型含义。

桌面层由 `ProjectModel` 管理输入和结果状态，`CalibrationController` 调度后台任务，`MainWindow` 通过 `ControllerContract` 发送请求并消费只读快照。任务 ID 和输入修订号用于丢弃过期回调；GUI 更新在主线程进行。

| 文件 | 用途 |
|---|---|
| YAML | OpenCV 格式的内参、畸变、位姿、观测点、重投影点及误差；可独立读取 |
| CSV | 逐图误差，列为 `image_id,file_name,path_utf8,model,point_count,rms_px` |
| `.camcalib.json` | 项目配置、图片引用、检测缓存与有效标定结果 |

项目文件不内嵌原始照片，图片路径尽可能相对项目文件保存；搬移项目时应保持目录关系。恢复时校验图片内容和缓存，输入变化会使对应缓存或结果失效。读取 YAML 用于查看参数，完整会话恢复使用 JSON 项目。字段定义以 `CalibrationSerializer` 和 `ProjectRepository` 为准。

## 测试与代码格式

```bash
# 单配置生成器（Ninja / Makefiles）
ctest --test-dir build/project --output-on-failure
# Visual Studio 多配置生成器
ctest --test-dir build/windows -C Release --output-on-failure
```

`tests/core/` 覆盖检测、双模型标定、去畸变、模拟数据和 CLI 流程；`tests/app/` 覆盖项目状态、参数/项目存储、后台界面流程和摄像头文件操作。算法测试使用合成数据，不依赖实体相机；界面测试使用 Qt offscreen 平台。
