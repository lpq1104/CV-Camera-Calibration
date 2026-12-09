# Camera Calibration

C++17 / OpenCV 4.10.0 / Qt Widgets 6.8.3 相机标定课程项目，目标平台 Windows + Ubuntu。

当前可用：A 的正式棋盘格角点检测、普通/鱼眼标定求解、重投影和去畸变、检测及完整标定 CLI 和自动测试。桌面 UI、控制器和项目存储仍在开发，不能将公共接口声明当作功能已完成。

## 组员入口

**B/C 拉取后先读：[拉取、模拟数据与后续分工](docs/BC拉取与继续开发.md)。** 本次是 A 核心与联调准备版，不是完整桌面发布。

- 全体：[岗位分工](相机标定-分工与对接文档.md)、[环境与对接契约](docs/开发环境与ABC接口对接-v1.md)。
- A/B/C：[A 算法交接、剩余任务与 CLI 用法](docs/A算法交接.md)。核心算法已实现，A 的真实实验、模拟结果和联调等交付尚未全部完成；根 CMake 仍由 C 整合。
- B：[Qt 模拟界面的构建与运行](src/ui/README.md)。界面通过 `src/contracts/ControllerContract.hpp` 接收数据和发起请求。
- 环境：[Windows 配置记录](docs/A开发环境配置记录-2026-11-30.md)。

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

提交源码、CMake、脚本、文档和数据清单。原始照片当前只保留在本地，组员从上游按脚本取得，避免默认再分发许可尚未确认的照片；图片类型与物理尺寸限制见 data/README.md。不要提交 DLL/LIB/EXE、下载包、构建缓存、个人路径或 IDE 配置。仓库尚未设置项目许可证，不为第三方素材推断授权。

## A 模块快速开始

先按环境记录准备 MSVC 2022、固定 CMake 与 OpenCV：

```powershell
python tools/download-environment.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/build-opencv.ps1
python data/download_cvbook.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/test-core.ps1 -Dataset
```

已安装 `.local/` 的本机直接执行最后一条即可。合成测试无需图片；`-Dataset` 额外检查下载的 82 张照片。Debug 库尚未安装，当前使用 Release。执行策略参数只作用于该子进程。

Linux 或自行安装依赖时可独立构建 A 模块（Ubuntu 实测仍待 C 完成）：

```bash
cmake -S src/core -B build/core -DCMAKE_BUILD_TYPE=Release -DOpenCV_DIR=/your/opencv-config-directory -DBUILD_TESTING=ON
cmake --build build/core --parallel 4
ctest --test-dir build/core --output-on-failure
build/core/calibration_detect_cli data/cvbook/normal/0.jpg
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
| 相机标定-分工与对接文档.md | A/B/C 职责、排期和整体验收目标 |
| docs/开发环境与ABC接口对接-v1.md | 全组环境、类型语义、状态/线程及存储契约 |
| docs/A算法交接.md | A 的实际进度、待办、三个算法入口、CLI 与验证记录 |
| docs/BC拉取与继续开发.md | B/C 拉取构建、模拟结果调用、接入步骤及本次检查边界 |
| docs/A开发环境配置记录-2026-11-30.md | 本机环境安装过程、脚本命令及历史检查证据 |
| docs/environment-windows-lock.json | 固定依赖版本、下载地址及 SHA-256 |
| src/contracts/CalibrationContracts.hpp | 公共配置/结果/错误类型、算法接口与工厂声明 |
| src/contracts/ControllerContract.hpp | B 请求操作、C 发布状态/结果的 Qt 抽象契约；不是控制器实现 |
| src/core/CalibrationEngine.cpp | 创建真实引擎，实现检测并分派标定/去畸变调用 |
| src/core/CalibrationSolver.hpp | 标定求解内部函数声明 |
| src/core/CalibrationSolver.cpp | 配置/视图校验、物点生成、双模型求解和逐图重投影 |
| src/core/Undistorter.hpp | 去畸变内部函数声明 |
| src/core/Undistorter.cpp | 内参校验、新内参、双模型映射和重采样 |
| src/core/CMakeLists.txt | 独立构建 A 模块、示例和测试；以后由根工程接入 |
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
| data/README.md | 候选照片来源、分组、尺寸信息和已知限制 |
| data/download_cvbook.py | 按 manifest 下载或核验原始照片，不覆盖不同内容文件 |
| data/cvbook/manifest.json | 每张候选照片的来源、文件名、字节数及 SHA-256 |
| data/cvbook/verification.json | 早期 Python OpenCV 图片检测记录，不是最新 C++ 标定实验结果 |

data/cvbook 下 normal/（45 张）、fisheye/（19 张）、supplementary/（18 张）均为候选原图，各图片由 manifest 逐一索引；normal 目录名不证明普通镜头。图片只留本地，后续可更换数据。

.local 下 cmake-3.28.6-windows-x86_64/ 保存构建工具，opencv-4.10.0-install/ 保存头文件、LIB/DLL 与包配置。build/core/ 保存增量构建、可执行程序和缓存；可重新生成。src/app、src/ui、src/io、src/evaluation、resources 等规划目录当前尚未出现，不代表其中功能已实现。
