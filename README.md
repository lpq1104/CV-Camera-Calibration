# Camera Calibration

最新状态见[文档索引](docs/README.md)与[项目检查](docs/状态与待办.md)。鱼眼实拍为 data/birdeye/actualdata 中 6 张，旧 45 张在备用子目录；normal 新增 3 张 board 图不属于旧实验。

C++17 / OpenCV 4.10.0 / Qt Widgets 6.8.3 相机标定课程项目，目标平台 Windows + Ubuntu。

当前可用：双模型算法与 CLI、基本桌面操作、后台算法、并排预览、YAML/CSV，以及含相对路径和缓存校验的项目保存恢复。历史 Windows 与 WSL Ubuntu 完整测试均 9/9 通过；2026-12-18 已在 build/demo-ready 重新构建并通过 Windows 9/9。项目菜单、路径规则及 normal 可重开样例见[项目保存恢复](docs/文件格式与保存恢复.md)；环境见[双系统记录](docs/构建与环境.md)，参数格式见[YAML/CSV 记录](docs/文件格式与保存恢复.md)。

normal 实拍验证已完成：13 张均检测成功，固定 10 张训练/3 张留出，Windows/Linux 实测结果与去畸变对比见[normal 实验记录](docs/普通相机实验.md)。纸张翘曲限制精度，不能将功能通过等同于高精度验收。

实现说明见[应用架构](docs/应用架构.md)，剩余任务统一见[状态与待办](docs/状态与待办.md)。

## 整个项目一条命令构建运行

本机已安装项目专用 MSVC/OpenCV/Qt 依赖时，从根目录执行：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-project.ps1
# 只编译并运行测试，不打开窗口：
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/run-project.ps1 -BuildOnly -Test
```

正式程序为 build/ui-adjustments/Release/camera_calibration.exe，模拟演示为同目录 camera_calibration_ui_demo.exe。正式程序不加载模拟结果。界面“文件”菜单提供图片导入、移除和参与选择。

Ubuntu 24.04 已实测的发行版依赖方式（Ubuntu/WSL 终端执行）：

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config qt6-base-dev qt6-base-dev-tools libopencv-dev fonts-noto-cjk x11-utils
CAMCALIB_USE_DISTRO_DEPS=1 bash tools/run-project-linux.sh --test
CAMCALIB_USE_DISTRO_DEPS=1 bash tools/run-project-linux.sh --run
```

实测 Linux 版本是 Qt 6.4.2、OpenCV 4.6.0；Windows 仍用 Qt 6.8.3、OpenCV 4.10.0。版本覆盖必须显式选择，默认 CMake 仍要求原固定版本。Linux 的固定版本源码依赖安装脚本 `tools/setup-linux.sh` 本次因下载慢未完成，不视为已验证安装路径。

自行提供原固定版本依赖时的通用构建入口：

```bash
cmake -S . -B build/project -DOpenCV_DIR=/path/to/opencv -DCMAKE_PREFIX_PATH=/path/to/qt -DBUILD_TESTING=ON
cmake --build build/project --parallel 4
ctest --test-dir build/project --output-on-failure
# 只构建无 Qt 算法：添加 -DCAMCALIB_BUILD_DESKTOP=OFF
```

## 开发文档

从 [docs 索引](docs/README.md) 按主题阅读：[构建环境](docs/构建与环境.md)、[算法接口与 CLI](docs/算法与接口.md)、[应用架构](docs/应用架构.md)、[文件格式与恢复](docs/文件格式与保存恢复.md)。模拟界面另见 [UI 说明](src/ui/README.md)。

## 目录与提交范围

```text
src/contracts/        共用数据类型和控制器契约
src/core/             A 算法与可独立使用的 CMake
src/mock/             B/C 专用双模型固定模拟结果，与生产算法分离
examples/             无 GUI 调用示例
tests/core/           A 算法回归测试
tools/                依赖/素材获取、构建与验证脚本
data/                 数据说明、下载脚本、来源和校验清单
docs/                 接口、环境、实现和验证记录
.local/               本机 CMake/OpenCV 安装（忽略，不上传）
build/                可再生成的构建缓存（忽略，不上传）
.git/                 Git 历史、分支和远程信息（不手动修改）
```

提交源码、CMake、脚本、文档和必要的数据说明。当前照片存放在 data/normal 和 data/birdeye，参数及替换计划见 data/README.md；旧 cvbook 下载方案已移除。不要提交 DLL/LIB/EXE、下载包、构建缓存、个人路径或 IDE 配置。仓库尚未设置项目许可证，不为第三方素材推断授权。

## A 模块快速开始

先按环境记录准备 MSVC 2022、固定 CMake 与 OpenCV：

```powershell
python tools/download-environment.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/build-opencv.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/test-core.ps1
```

已安装 `.local/` 的本机直接执行最后一条即可。合成测试无需图片；旧 -Dataset 开关针对已移除的 cvbook 布局，不适用于当前数据。当前数据见 data/README.md。Debug 库尚未安装，当前使用 Release。执行策略参数只作用于该子进程。

自行安装原固定版本依赖时可独立构建 A 模块；Ubuntu 发行版依赖可显式添加 `-DCAMCALIB_OPENCV_VERSION=4.6.0`：

```bash
cmake -S src/core -B build/core -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR=/your/opencv-config-directory -DBUILD_TESTING=ON
cmake --build build/core --parallel 4
ctest --test-dir build/core --output-on-failure
build/core/calibration_detect_cli data/normal/1.jpg
```

## GitHub 协作与清理

使用 feat/core-*、feat/ui-*、feat/io-* 分支；接口改动同时更新头文件、调用与文档。提交前 `git status --short`、`git diff --check`，确认未包含本机依赖或生成文件。本次整理不执行 commit/push，后续按组内仓库地址操作。

上传前执行 `python tools/check-upload.py` 检查 Git 候选文件与文档链接。**不要网页拖入整个目录**：Git 忽略规则不会自动作用于网页上传，本机 `.local`、`build`、照片及 `.git` 都不应手动上传。正常 Git 提交会按忽略规则筛选。

测试保留可复用测试源码和简明结果；临时叠加图、重复日志、下载压缩包和不用的依赖构建树检查后删除。保留已安装的 CMake/OpenCV、后续用于增量编译的 build/core、原始数据；需要重建依赖时重新运行下载/构建脚本。不要删除他人的实现、原始数据或修改 Git 元数据来清理工作区。

## 文件用途索引

下表覆盖项目自编源码、脚本、清单和文档。第三方安装文件、Git 内部文件和自动构建文件按所属目录管理，不逐项作为开发接口解释。

| 位置/文件 | 用途 |
|---|---|
| README.md | 项目入口、运行方式和本索引 |
| .gitignore | 忽略本机依赖、缓存、图片、日志和个人配置 |
| .gitattributes | 统一文本换行，声明图片为二进制 |
| docs/README.md | 按主题整理的构建、接口、应用、存储、实验与待办索引 |
| docs/environment-windows-lock.json | 固定依赖版本、下载地址及 SHA-256 |
| src/contracts/CalibrationContracts.hpp | 公共配置/结果/错误类型、算法接口与工厂声明 |
| src/contracts/ControllerContract.hpp | B 请求操作、C 发布状态/结果的 Qt 抽象契约；不是控制器实现 |
| src/core/CalibrationEngine.cpp | 创建真实引擎，实现检测并分派标定/去畸变调用 |
| src/core/CalibrationSolver.hpp | 标定求解内部函数声明 |
| src/core/CalibrationSolver.cpp | 配置/视图校验、物点生成、双模型求解和逐图重投影 |
| src/core/Undistorter.hpp | 去畸变内部函数声明 |
| src/core/Undistorter.cpp | 内参校验、新内参、双模型映射和重采样 |
| CMakeLists.txt | 统一构建现有模块、正式应用和测试 |
| src/Main.cpp | 正式桌面入口及文件菜单 |
| src/app/ | 项目模型、修订/结果状态和正式控制器基础 |
| src/contracts/CMakeLists.txt | 单一 Qt AUTOMOC 公共契约目标 |
| src/core/CMakeLists.txt | 独立构建算法、示例和测试，也已接入根工程 |
| src/mock/DemoData.hpp | 标明模拟身份的双模型数据包结构和工厂声明 |
| src/mock/DemoData.cpp | 固定 ID、K/D、点集、匹配 RMS、预览画布和失败行生成 |
| examples/detect.cpp | 单图 9×6 角点检测示例，输出原图角点坐标 |
| examples/calibrate.cpp | 完整目录读图→检测→标定→摘要→去畸变命令行示例 |
| examples/demo_data.cpp | B/C 无相机调用双模型模拟结果的最小示例 |
| tests/core/detection_tests.cpp | 合成棋盘格检测、点序、内存与非法输入回归 |
| tests/core/calibration_tests.cpp | 双模型参数恢复、单位、外参、重投影、噪声和异常回归 |
| tests/core/undistort_tests.cpp | 去畸变几何采样、视场、内存和非法参数回归 |
| tests/core/demo_data_tests.cpp | 双模型模拟结果的确定性、ID、点集与 RMS 一致性、独立缓冲检查 |
| tests/core/render_cli_fixture.cpp | 为 CLI 测试渲染两类合成棋盘格图片 |
| tests/core/cli_pipeline.cmake | 调用完整 CLI，核对输出/失败行为，清理成功测试生成物 |
| tools/download-environment.py | 按版本锁下载并解压本机依赖，校验哈希 |
| tools/build-opencv.ps1 | 用 MSVC 构建并安装项目专用 OpenCV |
| tools/check-environment.ps1 | 构建并运行环境冒烟检查，清理成功检查的临时图片 |
| tools/test-core.ps1 | 构建并运行算法/CLI 回归；可选真实候选数据检测，清理成功日志 |
| tools/check-upload.py | 只读检查实际 Git 上传候选、生成文件/大文件、文档链接与 JSON 清单 |
| tools/environment-check/CMakeLists.txt | 构建独立的无 Qt 环境检查程序 |
| tools/environment-check/main.cpp | 验证 C++17、读图、角点和双模型 API 是否可调用 |
| data/README.md | 当前照片设备、分组、尺寸与待确认事项 |
| tests/app/project_tests.cpp | 状态/修订/结果失效、旧回调和正式控制器导入测试 |
| tools/run-project.ps1 | 本机统一构建、可选测试和正式应用启动 |

当前 normal 有原 13 张及新增 3 张 board 图片；actualdata 有 6 张鱼眼实拍，另有 45 张备用图。实拍鱼眼为 HF900、21.4 mm；当前以课堂演示和前端细化为优先，求解限制见状态与待办。

.local 保存本机 CMake、OpenCV 和 Qt 依赖，build 为可再生成的构建目录。src/app、src/ui 已存在；src/io、src/evaluation、resources 仍待后续实现，不能将规划目录当作已完成功能。

Windows 已支持本机及 USB 摄像头预览、拍照和批量导入，使用说明见[相机采集](docs/相机采集.md)。
