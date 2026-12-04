# 开发环境与 A/B/C 接口对接 v1

> 算法进度（2026-12-04）：正式 detect()、calibrate()、对应重投影、undistort() 和完整 CLI 已实现。接入、用法与剩余交付统一见 [A 算法交接](A算法交接.md)。本文对检测行列下限已修正为 3，B/C 须同步参数校验；公共函数签名不变。

版本：1；制定日期：2026-11-29；适用成员：A 算法、B 界面、C 应用与存储。

这是本项目第一版执行基线。B/C 按本文和 `src/contracts/` 公共头文件开发，不各自复制数据结构。接口具体字段以头文件为准，本文约束其行为；若两者有冲突，应修订契约后再合入实现。本文件细化原《相机标定-分工与对接文档》，不改变其岗位分工。

## 1. 课程要求与实施决策

已核对[课程作业原文](https://cslinzhang.github.io/home/CV/Projects/camcalib.htm)。课程要求是桌面应用、清晰易用的操作、普通和鱼眼镜头支持、C++/OpenCV 实现，以及 Windows/Ubuntu/macOS 至少两个系统可编译。页面没有指定 Qt、C++ 标准、固定 RMS 阈值或棋盘格尺寸。

| 作业要求 | 本项目决定 | 最终证据 |
|---|---|---|
| 桌面应用、操作清晰 | Qt Widgets，导图→配置→检测→选择→标定→比较→保存 | 可运行窗口与演示记录 |
| 普通与鱼眼 | 显式选择 Pinhole/Fisheye；分别调用对应 OpenCV API | 两类已确认来源的数据、参数、去畸变示例 |
| C++、OpenCV | C++17、OpenCV 4.10.0；Python 仅用于辅助下载/检查 | C++ 命令行例程与桌面程序 |
| 至少两个操作系统 | Windows 11 x64 + Ubuntu 22.04 x86_64 | 同一提交的干净构建日志；Ubuntu 运行于实体机或虚拟机 |


## 2. 固定开发环境

选择成熟固定版本以降低联调差异，不追随机器上的最新版。所有成员使用相同 Qt/OpenCV 版本；后续升级须同时更新本文与两平台构建记录。

| 项目 | Windows 主平台（A/B，C 也可用） | Ubuntu 第二平台（C 主责） |
|---|---|---|
| 系统 | Windows 11 x64 | Ubuntu 22.04 LTS x86_64 |
| 编译器 | Visual Studio 2022，MSVC v143，x64 | GCC 11，g++-11 |
| C++ | C++17，无编译器扩展 | 同左 |
| Qt | Qt 6.8.3，MSVC 2022 64-bit 套件 | Qt 6.8.3，从对应源码构建到用户目录 |
| OpenCV | 4.10.0，使用同一 MSVC 工具链构建 | 4.10.0，使用 GCC 11 构建 |
| CMake | 3.28.6 | 3.28.6 |
| 工程生成器 | Visual Studio 17 2022，-A x64 | Unix Makefiles |
| 配置 | 首次统一 Release；调试时完整切换 Debug 依赖 | Release |

Qt 选择 Core、Gui、Widgets；测试可加 Test。误差图用 QWidget/QPainter 实现，不强制 Qt Charts、QML 或其他第三方图表包。OpenCV 只需要 core、imgproc、imgcodecs、calib3d 及其依赖，不需要 CUDA、contrib、Python、highgui。v1 不做实时采集，不要求 videoio。

Ubuntu 采用源码构建 Qt 的原因：不依赖在线安装器当前预编译 Linux 包的 glibc 基线；从 6.8.3 源码在 Ubuntu 22.04 本机构建，安装到 `$HOME/opt/qt-6.8.3`，启用 Widgets/XCB，关闭 examples/tests，完整先决依赖按 Qt 官方 Linux 文档安装。OpenCV 同理安装到 `$HOME/opt/opencv-4.10.0`。首次构建需联网取得依赖，随后记录源码版本、构建选项与安装目录。

Windows 打开“x64 Native Tools Command Prompt for VS 2022”构建。Qt、OpenCV、程序必须统一架构与 MSVC 工具链；统一动态 CRT（Release `/MD`，Debug `/MDd`），不能将 MinGW 或 Conda 的 Qt/OpenCV 二进制混入 MSVC 工程。MSVC 为项目源码启用 `/utf-8`。IDE 可自选，不能要求组员使用个人绝对路径。


## 3. 工程组织与构建约定（C 实施）

```text
src/contracts/CalibrationContracts.hpp  公共纯 C++/OpenCV 类型与 A 接口，已提供
src/contracts/ControllerContract.hpp   B/C 的 Qt 抽象控制器，已提供
src/core/                              A：真实 ICalibrationEngine 实现与工厂
src/app/                               C：控制器、状态模型、Worker、模拟算法
src/io/                                C：图像读取、JSON/YAML/CSV
src/evaluation/                        C：误差统计
src/ui/                                B：窗口、图片列表、预览与图表
examples/                              A：无 GUI 真实算法示例
tests/                                 各成员维护本模块验证
docs/                                  环境、实验、运行记录
```

C 实现根 CMake，目标名称固定为 `calibration_contracts`（INTERFACE）、`calibration_core`、`calibration_controller_contract`、`calibration_app`、`calibration_ui`、`calibration_cli`、`camera_calibration`。core 只依赖 contracts 和 OpenCV；controller_contract 是包含 ControllerContract.hpp 的 Qt Core AUTOMOC 库；app 和 ui 链接此库，避免分别生成同一基类的 moc 符号。最终 executable 组合模块，禁止 core 反向依赖 app/ui/evaluation。

根工程要求：`cmake_minimum_required(VERSION 3.28)`、C++17 REQUIRED、EXTENSIONS OFF；`find_package(OpenCV 4.10.0 EXACT REQUIRED COMPONENTS core imgproc imgcodecs calib3d)`；界面开启时 `find_package(Qt6 6.8.3 EXACT REQUIRED COMPONENTS Core Gui Widgets)`。CTest 用于自动验证。暴露 `CAMCALIB_BUILD_GUI=ON` 选项，OFF 时 core/CLI 不查找 Qt。

以下是根 CMake 实现后的统一构建入口，**现在尚未提供根 CMake，不能当作已成功执行的命令**。`OpenCV_DIR` 指包含 OpenCVConfig.cmake 的实际目录；`CMAKE_PREFIX_PATH` 指 Qt 安装前缀，由本机环境变量或不入库的 CMakeUserPresets.json 提供。

```powershell
# Windows PowerShell；先在本机设置 Qt6_DIR_PREFIX、OpenCV_DIR_PATH
cmake -S . -B build/windows -G "Visual Studio 17 2022" -A x64 "-DCMAKE_PREFIX_PATH=$env:Qt6_DIR_PREFIX" "-DOpenCV_DIR=$env:OpenCV_DIR_PATH"
cmake --build build/windows --config Release --parallel
ctest --test-dir build/windows -C Release --output-on-failure
```

```bash
# Ubuntu；先设置 QT6_PREFIX、OPENCV_CONFIG_DIR
cmake -S . -B build/ubuntu -G "Unix Makefiles" -DCMAKE_CXX_COMPILER=g++-11 -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT6_PREFIX" -DOpenCV_DIR="$OPENCV_CONFIG_DIR"
cmake --build build/ubuntu --parallel 4
ctest --test-dir build/ubuntu --output-on-failure
```

B 负责 Windows 运行依赖（windeployqt、OpenCV DLL）与窗口验证，C 负责 Ubuntu 依赖与运行记录。两人均须记录 git commit、编译器、Qt/OpenCV/CMake 的真实版本、完整命令和结果。CI/WSL 编译可辅助排错，不代替第二系统实际桌面运行的项目验收记录。

## 4. 公共类型：所有人必须遵守

直接 include `CalibrationContracts.hpp`，命名空间为 `camcalib`，契约版本 `kContractVersion=1`。C 维护公共文件；修改必须同步受影响调用，不能另建同名不同义结构。

- ImageId/resultId 为非空稳定字符串，由 C 生成 UUID；路径不是 ID。taskId 为 C 分配的非零递增值；revision 使用 uint64_t。算法接口单元调用可以不带 task，生产事件不得使用默认零 taskId。
- `CalibrationConfig.squareSize` 是用户显示单位下的边长；单位枚举 mm/cm/m，转换 mm 的因子分别为 1/10/1000。仅 A 在生成三维点时转换，C 不提前乘一次。保存配置保留原值和原单位。
- detect 只校验与检测相关的图像和棋盘格行列参数，不要求已知物理边长；calibrate 必须校验完整配置。因此默认 squareSize=0 时仍可先做检测，不能求解正式物理单位结果。
- 内角点不是黑白格子数；innerCols/innerRows 均至少 3（依据 OpenCV 检测器限制），边长必须有限且 >0；maxIterations 为正整数、epsilon 有限且 >0。A 必须校验；C 在调度前做同样的前置提示。
- 三维点由 A 唯一生成，顺序 `index=r*innerCols+c`，坐标 `(c*s_mm,r*s_mm,0)`。观测点与其一一对应，不按 x/y 重新排序。
- 图像坐标是原图 px，左上原点、x 向右、y 向下；显示缩放只在 B 的绘制变换中进行。
- `K` 使用 `cv::Matx33d`（固定 3×3 double），传入 OpenCV 时转换为 CV_64F 矩阵。普通 D 顺序固定为 `[k1,k2,p1,p2,k3]`；鱼眼为 `[k1,k2,k3,k4]`，不得互传。v1 不开放 rational/thin-prism 等扩展模型。
- `rvec/tvecMm` 是每张图片的标定板→相机变换 `Xc=R*Xboard+t`，rvec 是 Rodrigues 轴角向量（rad），平移单位 mm，不是固定全局相机位置。
- `CalibrationSolution` 是 A 的求解输出；C 设置 resultId/revision 并计算 ErrorSummary，组成最终 `CalibrationResult`。A 不依赖 C 的评估库。
- 所有参与图片必须同分辨率。不同分辨率应明确拒绝，不隐式缩放。参与列表中 ID 必须唯一，点数量必须等于 innerCols*innerRows，点坐标必须有限并在原图范围内。
- v1 至少 3 张完整有效视图才允许求解，这是工程下限，不是质量保证；实际仍建议约 15～25 张姿态多样图片。失败检测不能进入求解输入。
- `Outcome<T>` 是 `std::variant<T, OperationError>`；成功时持有 T，失败时持有错误。DetectionResult 只表示成功，失败返回 CornersNotFound 等错误，不用空 corners 冒充成功。C 映射为 ImageRow 的检测状态与错误。

## 5. A → C：同步算法接口

公共头文件声明 `ICalibrationEngine` 和 `makeCalibrationEngine()`。A 实现工厂，C 用构造注入持有 `unique_ptr<ICalibrationEngine>`，可换成 mock；不在生产算法里塞模拟分支。

| 方法 | 输入 | 成功输出 | 行为要求 |
|---|---|---|---|
| detect(imageId,image,config) | 非空 ID、原图、配置 | DetectionResult | 完整原图角点，记录尺寸；无完整棋盘格返回错误 |
| calibrate(views,config) | 有效且选中的 CalibrationView | CalibrationSolution | 普通 cv::calibrateCamera；鱼眼 cv::fisheye::calibrate；保留 OpenCV 返回 RMS；输出逐图位姿/观测/重投影 |
| undistort(image,solution,options) | 原图、有效解、视场选项 | UndistortResult | 尺寸必须等于解的 imageSize；输出拥有独立内存的图和 newK |

detect 接受 CV_8UC1 灰度或 CV_8UC3 BGR，其他类型返回 InvalidImage。A 内部转灰度检测，必要时亚像素优化。v1 使用传统检测；鱼眼不依赖 FAST_CHECK 快速拒绝，可按需回退更稳健检测方式。算法不写文件、不显示窗口、不调用 waitKey、不退出进程。

普通模型固定 flags=0；鱼眼固定 RECOMPUTE_EXTRINSIC | CHECK_COND | FIX_SKEW；终止条件来自 SolverOptions。失败时不静默换模型、删视图或修改选项。输出 K、D、外参和 RMS 必须有限，fx/fy>0，K 最后一行 `[0,0,1]`，长度/ID/尺寸符合约定；否则 InvalidResult/CalibrationFailed。

fieldOfView 范围 [0,1]，映射到普通 getOptimalNewCameraMatrix 的 alpha 或鱼眼 estimateNewCameraMatrixForUndistortRectify 的 balance；并不承诺两者视场数值等价。v1 始终保持输入大小、不自动裁切 ROI，允许黑边，R=I，通过对应模型生成映射并 remap。B 标注黑边含义，不能将输出 newK 覆盖原始标定 K。

所有调用是同步、无 GUI 的；C 放到后台 Worker 执行。同一引擎实例由单一 Worker 串行使用。A 捕获 cv::Exception 并转换为业务错误；C 的线程边界另做异常兜底，不能让异常穿过 Qt 事件循环。输入只读、输出自有；cv::Mat 浅拷贝不构成独立快照，任务启动时 C 必须 clone 图像，信号发出后生产者不再修改发布的缓冲区。

调用示例（C Worker 内部）：

```cpp
auto engine = camcalib::makeCalibrationEngine();
auto answer = engine->detect(record.imageId, ownedImage, config);
if (auto* error = std::get_if<camcalib::OperationError>(&answer)) {
    // 记录失败图并发出包含 taskId/revision 的错误；继续下一张。
} else {
    const auto& detection = std::get<camcalib::DetectionResult>(answer);
    // 成功缓存与原输入 revision 关联；选中且成功的图才组成 CalibrationView。
}
```

## 6. B ↔ C：窗口只调用控制器

C 的 CalibrationController 继承已提供的 `ControllerContract`，B 的模拟控制器也继承该基类。C 实现全部虚槽和 snapshot()；B 持有基类指针，通过同一接口切换模拟/真实控制器。

| B 发出的请求 | C 的唯一职责 |
|---|---|
| requestImport(QStringList)、requestRemove(imageId) | 读取/识别图片、分配 ID、更新模型与 revision |
| requestSetSelected(id,bool)、requestSetConfig(config) | 校验、更新模型、失效结果 |
| requestPreview(id) | 返回原图；更新预览选择，不递增输入 revision |
| requestDetect()、requestCalibrate() | 检查前置条件、固定输入快照、启动 Worker |
| requestUndistort(id,options) | 校验当前结果、后台调用 A、返回预览 |
| requestCancel() | 在允许取消的阶段停止；不可中断阶段拒绝伪立即取消 |
| requestSaveProject(path)、requestLoadProject(path) | JSON 项目保存与恢复；恢复后发布快照/问题 |
| requestExport(path,ParametersYaml/ErrorsCsv) | 只导出当前有效结果 |

QString/QStringList 仅用于 Qt 层的文件路径；进入核心/序列化字段时明确转 UTF-8。图表点击通过 ImageId 调用 requestPreview，禁止按列表下标或文件名碰巧匹配。

| C 发出的事件 | B 的处理 |
|---|---|
| stateChanged(SnapshotPtr) | 整体刷新列表、配置、状态、按钮；初次连接后读取 snapshot() |
| progressChanged(ProgressInfo) | 显示阶段/进度；total=0 显示忙碌；按 cancellable 显示取消能力 |
| detectionReady(context,DetectionPtr) | 缓存当前 revision 的完整原图角点用于叠加 |
| resultReady(context,ResultPtr) | 显示参数、逐图误差与重投影；按 ID 关联 |
| previewReady(context,id,ImagePtr) | 等比例显示对应原图，只接收当前预览请求 |
| undistortReady(context,id,ImagePtr,newK) | 与原图同尺度比较，仅作为显示结果 |
| operationFailed(context,error) | 显示可读错误、关联图片；detail 进日志 |
| operationFinished(context) | 结束该任务的进度显示；最终按钮依 stateChanged |

ProjectSnapshot 是只读展示快照，不包含 B 可以自行修改的项目模型。canDetect/canCalibrate/canExport/canCancel/canSave 是 C 的最终权限；B 按它们启用按钮，C 在请求入口也要校验。ImageRow.rmsPx 只在结果当前有效时有值，检测失败原因写 detectionError。B 不自行设定有效结果、不生成导出 YAML、不计算另一套 RMS。

所有 request 槽、公开信号以及 snapshot() 均在 GUI 线程调用；Worker 通过队列回到 C 控制器，由 C 检查时效后再公开信号。跨线程用到的自定义类型须在首次连接前 qRegisterMetaType；公共 Qt 头文件已声明主要 payload 类型，新增跨线程类型由 C 补充声明与注册。信号使用 shared_ptr<const T> 以固定发布后生命周期，但仍必须遵守 cv::Mat 发布后不修改的约束。B 转 QImage 时处理 BGR/RGB 与 bytesPerLine，并 copy() 获得独立缓冲。

## 7. C 必须实现的状态与任务规则

1. 输入增删、配置实际改变、参与选择改变：revision 递增，旧结果失效，canExport=false，清空逐图 RMS。配置相同值重复设置可无操作。角点坐标缓存可按依赖复用，但进入新任务时必须重新关联/校验 revision；棋盘格行列变更必须重新检测。
2. 状态主线：Empty→NeedsDetection→Detecting→ReadyToCalibrate→Calibrating→ResultValid。失败进入 Failed，保留可修复输入；重试能力由快照给出。检测后选中有效图不足 3 张不能进入可标定状态。未配置合法物理尺寸可以检测，不能正式标定/导出。
3. v1 全局只运行一个后台任务，包含去畸变/预览读取/保存恢复。运行期间禁止输入修改，相关请求返回 Busy；第二次任务不排重复队列。busy=false 与 task 完成顺序必须一致。
4. 每个请求 C 生成新的 taskId 并捕获 revision，进度/完成/错误均带上下文。丢弃旧 task 或旧 revision 的后台回调；预览还须检查最新 preview task/id，即使 revision 相同也不能被较早预览覆盖。
5. 逐图检测在图片之间检查取消；标定内部求解 v1 不可取消，canCancel=false、cancellable=false。取消成功后保留已完成检测，恢复可操作状态，发 Cancelled 及 operationFinished。关闭窗口等待 Worker 正常结束，禁止强制 terminate 线程。
6. 每个已接受任务发且只发一次 operationFinished。检测中单张失败可 operationFailed 后继续，不能将其当作整个任务已结束；最终汇总成功数。求解/去畸变失败不发布 resultReady/undistortReady。
7. 加载项目替换当前输入时必须丢弃旧任务关联，建立新的本会话 revision；恢复缓存经配置/文件哈希核对后才可重绑当前 revision，绝不直接信任磁盘上的旧 revision 数字。B 在切换有未保存修改的项目之前提供保存/放弃/取消选择。

## 8. C 的误差和文件约定

逐图 RMS=`sqrt(sum_j(||observed_j-projected_j||²)/n_i)`；总体 RMS=`sqrt(sum_i sum_j(||observed_ij-projected_ij||²)/sum_i n_i)`，单位 px。不能使用 L2/n，也不能平均各图 RMS 代替总体 RMS。错误/空点集返回 InvalidPoints，不输出 NaN 成功。保留 OpenCV RMS 和自算 RMS；可用绝对差 1e-3 px 作为回归排查提示，不作为课程精度标准。浮点差异按实际点精度记录。

由 C 实现以下非 GUI 接口（可放 src/evaluation 和 src/io 的各自头文件）：

```cpp
Outcome<ErrorSummary> evaluate(const std::vector<ViewProjection>& views);
Outcome<Success> saveCalibration(const std::string& pathUtf8, const CalibrationResult& result);
Outcome<CalibrationResult> loadCalibration(const std::string& pathUtf8);
Outcome<Success> exportErrorsCsv(const std::string& pathUtf8,
    const CalibrationResult& result, const std::vector<ImageRecord>& images);
```

YAML 顶层字段固定为 schema_version=1、contract_version=1、result_id、input_revision、model（pinhole/fisheye）、image_width、image_height、config（inner_cols/inner_rows/square_size/unit/max_iterations/epsilon）、K、D、opencv_rms_px、overall_rms_px、error_definition（point_rms_px）、translation_unit（mm）、views。unit 字符串为 mm/cm/m；K 为 OpenCV 3×3 CV_64F 矩阵，D 为 N×1 CV_64F 矩阵。views 是列表，每项含 image_id、rvec（3 个 double）、tvec_mm（3 个 double）、observed/projected（各为列表，每点 [x,y]）、point_count、rms_px。模型约定隐含固定 flags；保存时另记录实际 flags 的整数与名称，加载须与 v1 模型固定选项一致。

加载严格校验版本、必填字段、枚举、K/D 形状、有限性、正焦距、点数/ID 对齐、RMS 与点集一致性。对 standalone YAML 成功加载只返回数据，不自动成为当前项目有效结果。正常导出不得包含过期结果；原子保存（QSaveFile 或临时文件提交替换），失败不破坏已有文件。中文路径由 QFile 读字节 + imdecode，输出同理可 imencode + QFile，避免依赖 OpenCV 对 Windows 路径的处理。

JSON 项目由 C 存储配置、相对路径、ID、选择、文件 size/mtime/SHA-256 和可选缓存；固定 schema_version=1。缺失/变化文件逐条 OperationError（MissingFile/InputChanged），缓存无效但仍恢复配置/列表。保存结果使用与 YAML 相同语义的唯一结果映射，禁止两套模型字段定义。项目详细 JSON 布局由 C 在实现首次保存前补入 docs，B 不解析项目文件。

CSV UTF-8（可带 BOM）列名固定：image_id,file_name,point_count,rms_px；每视图一行，含逗号/引号/换行字段按 CSV 规则转义，浮点采用小数点、不依赖系统 locale。总体 RMS 由界面/结果字段提供，不混进图片行。CSV 与图表必须来自同一 ErrorSummary。

## 9. B/C 立即可以领取的工作与联调验收

**B：** 基于 ControllerContract 写 MockController，提供普通/鱼眼两种模拟显示、检测失败行、进度、过期状态；完成参数面板、按 imageId 联动、原图坐标角点叠加、去畸变同尺度比较。明确标注模拟结果，不当作真实实验。界面最少在 1280×720、1920×1080 与 100%/150% 缩放检查。

**C：** 根 CMake 与基类 AUTOMOC、ProjectModel/Controller/Worker、可注入 MockEngine、ErrorEvaluator、项目保存恢复与导出；先用 mock 验证完整状态链，再替换 A 工厂。读取输入文件和路径兼容由 C 主责。

**A：** 实现头文件中的三个同步方法与工厂、CLI、真实双模型数据和运行记录。普通数据来源与未知方格尺寸仍需落实；不妨碍 B/C 使用明确标注的模拟数据先开发。

首轮验收必须实际运行：

- core/CLI 在不开 GUI 时可构建；同一 contracts 被三方 include，无复制结构。
- 同一任务重复点击只执行一次；逐图检测有进度；失败图不进入标定输入。
- 模型 D 长度分别为 5/4；原图尺寸不一致被拒绝；参数非法和无有效图有明确错误。
- 修改配置/选择后结果失效；切换预览不失效；过期/较早预览回调不覆盖当前显示。
- 用可手算数据核对 RMS，例如单点残差 (3,4) 得 5 px；两图点数不等时验证加权总体公式。
- YAML 重读一致，JSON 搬移目录后恢复；缺文件/图片替换有提示；中文空格路径可用。
- 同一提交在 Windows 和 Ubuntu 构建，并实际启动界面走主流程。真实数据标定与误差记录完成前，不声称算法或双模型验收已完成。

## 10. 官方依据

- [课程任务](https://cslinzhang.github.io/home/CV/Projects/camcalib.htm)：四项硬要求的依据。
- [Qt 6.8 平台支持](https://doc.qt.io/qt-6.8/supported-platforms.html)：工具链与平台范围；Linux 安装方式需考虑预编译包的 glibc 基线。
- [Qt 6.8 Linux 构建依赖](https://doc.qt.io/qt-6.8/linux-requirements.html)：Ubuntu 源码构建和 XCB 依赖依据。
- [OpenCV 4.10.0 发布](https://github.com/opencv/opencv/releases/tag/4.10.0)、[普通标定 API](https://docs.opencv.org/4.10.0/d9/d0c/group__calib3d.html)、[鱼眼 API](https://docs.opencv.org/4.10.0/db/d58/group__calib3d__fisheye.html)：模型/参数/函数依据。
- [CMake 3.28 文档](https://cmake.org/cmake/help/v3.28/)、[Qt 元类型](https://doc.qt.io/qt-6.8/qmetatype.html)：构建和队列传参依据。

验收状态更新（2026-11-30）：已配置 A 的 Windows MSVC/CMake 3.28.6/OpenCV 4.10.0 Release 环境，并通过无 Qt 的 C++17 验证程序实际编译 CalibrationContracts.hpp、读取中文路径图片、检测 54 个角点及调用双模型重投影 API。见 [A 开发环境配置记录](A开发环境配置记录-2026-11-30.md)。Qt 环境、ControllerContract.hpp 编译、正式算法实现、控制器、根 CMake 和 Ubuntu 实测尚未完成；不能将契约声明当作已有功能。
