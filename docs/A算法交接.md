# A 算法交接

更新：2026-12-04。本文合并原检测、标定、去畸变/进度、完整 CLI 四份交接文档，作为 A 的统一使用入口。跨成员字段、状态、文件格式以 [全组接口契约](开发环境与ABC接口对接-v1.md) 和 src/contracts 头文件为准；环境安装详见 [Windows 配置记录](A开发环境配置记录-2026-11-30.md)。

## 1. 完成状态与剩余任务

**A 的核心算法和完整无 GUI 示例已实现，全部岗位交付尚未完成。**

| 已完成 | 证据与范围 |
|---|---|
| Windows 开发环境 | MSVC 19.43 x64、C++17、OpenCV 4.10.0、CMake 3.28.6、Release |
| 公共契约、引擎工厂 | 接口版本 1；C 可注入真实/模拟引擎；Qt 契约未进行 moc 编译验证 |
| detect() | 完整棋盘格、亚像素点、SB 回退、错误处理；候选数据 82/82 检测成功 |
| calibrate() 与重投影 | 普通/鱼眼、单位换算、K/D、逐图外参及点集；合成真值验证通过 |
| undistort() | 双模型视场、独立图像、同尺寸输出、参数校验；几何测试通过 |
| 无 GUI 示例与回归 | 检测/完整标定/模拟数据 CLI；新增模拟数据后 CTest 5/5 通过 |
| B/C 固定模拟结果 | 双模型工厂、点集与匹配统计、内存画布和失败行；见 [B/C 拉取说明](BC拉取与继续开发.md) |

下一步执行清单（按顺序推进，第 3 项可与前两项并行；全部仍待完成）：

- [x] **1. 提供 B/C 的固定模拟数据代码。** src/mock 的 makeDemoData() 提供双模型固定参数、位姿、点集、匹配统计、画布和失败行；examples/demo_data.cpp 展示调用，已通过一致性测试。B/C 实际拉取、接入与确认属于下一项，不视为已完成联调。
- [ ] **2. 固定交接版本并完成首轮联调。** 将源码、公共头文件、统一交接文档和构建命令交给 B/C，记录对应 Git 提交号；C 从自己的环境构建 calibration_core 并通过工厂调用三个接口。完成标准：B 的操作经 C Worker 调用 A，能展示结果、失败原因及去畸变；A 复核单位、模型、点序与显示，协助验证结果失效流程。组内 GitHub 提交/推送按实际协作安排执行，不把本地代码完成视为已上传。
- [ ] **3. 落实最终数据来源和棋盘格参数。** 决定重新拍摄还是采用公开数据；分别确认两类镜头、分辨率、固定焦距设置、内角点行列、实际边长/单位及使用范围。完成标准：更新 data/README.md 与图片清单；不再用 normal 目录名推断镜头类别，不猜测尺寸。
- [ ] **4. 筛图并冻结拟合/留出清单。** 每类先争取约 15～25 张清晰、姿态多样的有效拟合图，并另留若干验证图；数量仅为起步建议。完成标准：覆盖中心/边缘、不同距离和倾角，记录模糊/反光等剔除原因；首次拟合前保存两份清单，留出图放到独立目录。
- [ ] **5. 跑通双模型真实标定并整理输出。** 使用确认参数运行完整 CLI，检查 K/D、逐图位姿、OpenCV RMS 和去畸变效果。完成标准：两类镜头各保留配置、输入清单、摘要、代表性原图/效果图与复现命令；正式参数及误差文件与 C 的 YAML/CSV 导出对齐。不能仅凭低 RMS 宣称参数准确。
- [ ] **6. 补充并运行独立留出验证。** 现有完整 CLI 会用全部有效输入拟合，尚不能代替此任务；需要独立验证入口或实验程序，固定已求出的 K/D，仅估计留出图的板位姿，再用对应模型重投影。完成标准：验证图不参与内参求解，分别报告拟合与验证误差、方法和效果，不将留出图再次传给 calibrate()。
- [ ] **7. 完成算法报告与演示材料。** 汇总来源、配置、求解选项、训练/验证数量、误差、效果及限制。完成标准：他人按说明可复现实验；A 能解释内参、两种畸变模型、板到相机外参和点 RMS，并演示双模型结果。
- [ ] **8. 配合跨平台与最终验收。** C 主责 Ubuntu，A 解决算法依赖和数值差异；记录同一提交在两平台的构建/运行证据。完成标准：修复联调问题，完成一次非主责模块操作验证，检查提交不含本机依赖和临时产物，与 B/C 共同排练。

**当前立即同步此版本供 B/C 拉取，推进第 2 项，同时着手第 3 项。** 上传前的命令与职责见 BC拉取与继续开发.md；本轮未代为 commit/push。真实数据确认不必等界面全部完成。

Qt 界面由 B、控制器/线程/项目存储/正式 YAML/CSV 和独立误差统计由 C 主责。当前没有这些模块的完成证据，不以接口声明或本地算法测试代替整体验收。

## 2. C 如何接入算法

C 链接 calibration_core，include `CalibrationContracts.hpp`，通过工厂持有 ICalibrationEngine。不要直接依赖 CalibrationSolver.hpp/Undistorter.hpp，它们是内部实现。

```cpp
auto engine = camcalib::makeCalibrationEngine();
auto detection = engine->detect(imageId, originalImage, config);
auto solution = engine->calibrate(selectedSuccessfulViews, config);
// solution 成功后，取出 CalibrationSolution 再去畸变。
if (const auto* value = std::get_if<camcalib::CalibrationSolution>(&solution))
{
    auto preview = engine->undistort(originalImage, *value, options);
}
```

所有方法同步、无 Qt、不读写文件、不修改输入。C 固定输入快照并放到 Worker 串行调用，按 taskId/revision 丢弃旧回调，再向 B 发布。Outcome<T> 成功持有 T，失败持有 OperationError；错误的 code/message/imageId/detail 分别供逻辑、用户提示、定位和日志使用。OpenCV 异常在算法边界转换，C 线程边界仍须兜底。

### detect()

- 输入非空 imageId 和二维 CV_8UC1 灰度/CV_8UC3 BGR，支持非连续 ROI。行列均至少 3；未知物理边长不阻止检测。
- 先 findChessboardCorners（自适应阈值、归一化，无 FAST_CHECK），成功后 cornerSubPix；失败则回退 SB（NORMALIZE_IMAGE/EXHAUSTIVE/ACCURACY），直接使用其亚像素输出。
- 成功返回 ID、原图尺寸、完整原图 px 角点；不返回部分成功点集。点序是检测器的棋盘格逐行序列，不按像素 x/y 排序。对称棋盘格允许相差 180° 的合法方向，不声称识别唯一实体原点。
- 常见错误：InvalidConfig、InvalidImage、CornersNotFound、InvalidPoints。图像文件读写由 C 适配，建议文件系统读字节后 imdecode。

### calibrate()

- 配置合法，至少 3 张完整有效视图，ID 非空唯一，正尺寸且分辨率一致；点数等于行×列，观测有限且在图像内，拒绝坍缩/共线点集。三图仅为工程下限，不代表足够覆盖。
- 物点顺序 `index=row*innerCols+col`，坐标 `(col*s_mm,row*s_mm,0)`；A 将 mm/cm/m 分别乘 1/10/1000，只转换一次，配置保留原显示单位。
- 普通：cv::calibrateCamera，flags=0，D 为 `[k1,k2,p1,p2,k3]`；鱼眼：cv::fisheye::calibrate，RECOMPUTE_EXTRINSIC | CHECK_COND | FIX_SKEW，D 为 `[k1,k2,k3,k4]`。不静默换模型/删视图/改求解选项。
- 返回 3×3 double K、D、OpenCV RMS，以及按输入顺序对应的 imageId/rvec/tvecMm/observed/projected。逐图外参表示板→相机：`Xc=R*Xboard+t`，rvec 为 rad，平移 mm。
- C 填 resultId/inputRevision，独立统计 ErrorSummary，再组成最终 CalibrationResult。算法不生成另一套正式误差报告；重投影允许越出图像，但不能有 NaN/Inf。
- 配置/视图问题按具体错误返回；OpenCV 求解异常为 CalibrationFailed，结果异常为 InvalidResult。成功返回不保证数据覆盖充分或内参绝对准确。

### undistort()

- 使用有效 K/D/模型/原图尺寸；C 负责确认结果没有过期。输入类型同检测，必须与标定分辨率相同，宽高均小于 32767。
- 检查有限正焦距、零 skew、K 最后一行 `[0,0,1]`、对应模型 D 长度及有限性；不要求训练外参或物理边长参与去畸变。
- fieldOfView∈[0,1]；普通映射为 alpha，鱼眼映射为 balance，不承诺同一数值具有相同视场。分别生成 newK、对应模型映射并 remap，R=I、双线性插值、越界填黑。
- 输出同尺寸/类型，独立内存，不自动裁切 ROI；newK 仅用于输出图，不覆盖原 K，也不能直接用它解释原图角点。D 全零也不能直接跳过去畸变，尤其鱼眼模型仍不同于普通针孔。
- 常见错误：InvalidImage、ImageSizeMismatch、InvalidConfig、InvalidResult。没有 ID 入参，C 按预览请求关联图片。发布后生产者不得再改写缓冲。

## 3. 构建与完整 CLI

C 的根工程可 `add_subdirectory(src/core)`；A 也可独立 `cmake -S src/core -B build/core ...`。生成 calibration_core/calibration_contracts；BUILD_TESTING 控制测试，CAMCALIB_CORE_EXAMPLES 控制示例。不链接 Qt/app/evaluation，不复制另造公共结构。

Windows 已安装项目依赖后：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/test-core.ps1
$savedPath = $env:PATH
try {
    $env:PATH = (Resolve-Path '.local/opencv-4.10.0-install/x64/vc17/bin').Path + ';' + $savedPath
    .\build\core\Release\calibration_cli.exe --help
    # 参数写法示例，实际必须替换为已确认的数据和方格尺寸。
    .\build\core\Release\calibration_cli.exe fisheye 9 6 30 mm 'D:\采集图片' 'build\new-run' 0.5
} finally {
    $env:PATH = $savedPath
}
```

```text
calibration_cli <pinhole|fisheye> <cols> <rows> <square-size> <mm|cm|m> <input-directory> <new-output-directory> [field-of-view:0..1]
calibration_detect_cli <9x6-image>
```

Linux 构建命令见根 README；尚未实际验证 Ubuntu。

完整 CLI 只扫描输入目录第一层 jpg/jpeg/png/bmp/tif/tiff（忽略扩展名大小写），排序后处理，支持中文/空格路径。无法读图或检测失败时记录并跳过；不足有效视图或混合分辨率时整体失败。有效原图只读取一次并保留缓冲，因此面向课程规模数据，不适合无上限批量加载。

输出目录必须全新，标定成功后才创建；生成 image-N-undistorted.png 和 UTF-8 summary.txt。摘要含配置、K/D、OpenCV 拟合 RMS、跳过原因、输入/输出对应、逐图 rvec/tvec_mm/newK，并打印到终端。ID 只是本次示例编号，不替代应用的持久 UUID。摘要不是正式 YAML/JSON/CSV，也不做自动验证集划分。写入中途失败会报非零并提示部分输出，不覆盖或自动删除用户结果。

正常/--help 返回 0，参数个数错误返回 2，内容/求解/写入错误返回 1。检测 CLI 只打印单图角点，不输出标定参数。

## 4. 已有验证与限制

最近 Windows/MSVC/OpenCV Release 回归 **4/4 通过**：检测、标定、去畸变、CLI 全流程（约 3.47 秒，历史记录；本次文档合并不重新运行算法测试）。

上传前更新：加入模拟数据测试后，当前目录 **5/5 通过**（约 3.25 秒）；同步候选文件与干净源构建检查结果见 B/C 拉取说明。模拟代码不进入正式 calibration_core，引入后修正了公共目标的 MSVC UTF-8 选项传播，避免新调用方误读中文头文件。

- 检测：灰度/BGR、双模型、点序、输入不变、非连续 ROI、遮挡/空图/非法参数；候选照片 45+19+18=82 张均检测成功，Image17.png 依赖 SB 回退。此结果不证明其镜头类别。
- 标定：独立已知 K/D 和 16 组合成姿态，mm/cm/m 换算，噪声、输入重排、错误输入；K 最大元素偏差 <0.02 px、平移偏差 <0.05 mm、旋转向量偏差 <0.001、无噪声 RMS <0.001 px，自算/返回 RMS 差 <1e-4 px。另一合成位姿投影偏差 <0.02 px。这些仅是合成测试阈值。
- 去畸变：梯度图独立反算原图采样位置，验证几何、视场、越界填黑、内存独立及非法 K/D/图像。
- CLI：每模型渲染 10 张合成棋盘格和一张伪图片，实际调用程序，检查摘要、至少 3 张输出、坏图记录、拒绝覆盖和零边长；合成测试不替代真实鱼眼实测。

成功测试自动删除 CTest 日志及 cli-pipeline-temporary；失败保留诊断材料，确认无用后再清理。保留源码与增量构建，不提交临时图片、依赖或二进制。早期 CTest 仪表板初始化曾异常退出，目前采用 enable_testing 的本地入口；未改工具链。

## 5. 参考实现检查

核查过 [普通示例](https://github.com/csLinZhang/CVBook/blob/main/chapter-10-imaging%20model%20and%20intrinsics%20calibration/monoCalib/monoCalib.cpp) 与 [鱼眼示例](https://github.com/csLinZhang/CVBook/blob/main/chapter-10-imaging%20model%20and%20intrinsics%20calibration/fisheyeCameraCalib/cameracalib/cameracalib.cpp)，未直接复制源码。普通示例使用自定义求解器，本项目直接调用课程要求的 OpenCV API；物点按本项目坐标约定生成，不沿用示例的行作 x；不沿用 L2/n 误差公式，也不带入固定路径、尺寸、窗口等待和进程退出行为。

API 依据：[普通标定](https://docs.opencv.org/4.10.0/d9/d0c/group__calib3d.html)、[鱼眼模型](https://docs.opencv.org/4.10.0/db/d58/group__calib3d__fisheye.html)、[remap](https://docs.opencv.org/4.10.0/da/d54/group__imgproc__transform.html)。
