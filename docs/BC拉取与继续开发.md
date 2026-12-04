# B/C 拉取后的接入与下一步

版本定位：A 核心算法与联调准备版，2026-12-04。当前不是完整桌面应用发布。公共接口版本仍为 1，正式引擎与模拟数据分别构建，模拟代码不注入生产算法。

## 1. 上传与拉取

仓库根目录是 **CV-Camera-Calibration**，不要把它外层的课程文件夹一起上传。优先使用 Git 客户端的正常提交：`.gitignore` 会排除 `.local`、`build`、候选图片等；网页拖整个目录不会自动按该规则筛选。若必须网页上传，仅选择 README、.gitignore、.gitattributes、分工文档、src、examples、tests、tools、docs 及 data 中的脚本/README/JSON，不能拖入照片或本机依赖。

上传前在仓库根目录运行 `python tools/check-upload.py`，随后检查 `git status --short`，再自行提交并推送。本次未代为创建提交/推送。当前 origin 为 `https://github.com/lpq1104/CV-Camera-Calibration.git`，上传时确认仍是小组实际使用的仓库。不要上传 `.git`；正常 push 会传输提交历史。

B/C 正常 clone/pull 后，先读根 README → 本文 → docs/A算法交接.md → 全组接口契约。不要覆盖另一成员已经写好的根工程或应用实现。此次没有根 CMake，C 可把 A 模块接入自己的根 CMake。

## 2. 先在本机构建，不依赖 A 的绝对路径

环境基线：C++17、OpenCV 4.10.0、CMake 3.28.6；Windows MSVC 2022 x64，Ubuntu GCC 11。Qt 6.8.3 用于界面与控制器，A 核心、模拟数据和示例均不依赖 Qt。具体安装见环境记录与锁定文件。

Windows 可按顺序运行：

```powershell
python tools/download-environment.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/build-opencv.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/test-core.ps1
```

无需先下载照片，默认测试在内存生成合成数据。环境脚本的 Python 只需标准库。Linux 按 README 的独立构建命令使用本机 OpenCV_DIR；Ubuntu 尚待实际验证。

完整标定示例目标为 calibration_cli，模拟数据示例为 calibration_demo。Windows 运行前将 `.local/opencv-4.10.0-install/x64/vc17/bin` 临时加入当前进程 PATH，方法见 A算法交接。开发者个人路径只放本机配置，不提交。

## 3. 模拟数据如何使用

源码 `src/mock/DemoData.hpp/.cpp`，链接目标 **calibration_mock**，示例 `examples/demo_data.cpp`。可通过 CAMCALIB_BUILD_DEMO=OFF 关闭，不影响 calibration_core。C 在根工程中 add_subdirectory(src/core)，B 的模拟界面链接 calibration_mock 即可；不需要再解包文件。

```cpp
#include "DemoData.hpp"

auto data = camcalib::demo::makeDemoData(camcalib::LensModel::Fisheye);
// 普通模型使用 LensModel::Pinhole。每次调用创建独立对象/图像缓冲。
const auto& result = data.result;
const auto& rows = data.images;
const auto& previewCanvases = data.canvases;
```

每种模型均提供：640×480、9×6/30 mm 合成棋盘格配置、K/D、3 幅成功视图的外参和各 54 个观测/重投影点、检测结果、逐图/总体 RMS，另有 1 幅不参与求解的失败行及对应错误。images/canvases 同序，所有关系以 imageId 为准；失败行无成功 DetectionResult。pathUtf8 为空，因为画布在内存生成，没有伪造本地文件路径。

逐图 RMS 约为 0.625/1.25/1.875 px；总体使用全部点平方残差计算，不是逐图 RMS 平均。已计算统计仅用于联调期对照，C 正式 ErrorEvaluator 应独立重算并比较，不依赖模拟库作为生产统计实现。

**必须显示模拟标识**：simulated=true、banner 含 MOCK、所有 ID 含 MOCK。画布只是联调显示素材，不是实拍照片/可重新检测的棋盘格。不要送入真实 detect()，也不要当作实验精度证据。openCvRmsMeasured=false；结构内 openCvRmsPx 只是与合成总体残差相同的兼容占位，不是 OpenCV 求解器测量值，界面须隐藏“实测 OpenCV RMS”或标注“模拟值”。

固定 resultId/inputRevision 只属于演示；C 在任务快照中使用时必须复制并重绑当前任务版本，不能用模拟 revision 覆盖真实状态。B 切换两种模型，检查对应 D 长度分别为 5/4。

## 4. B 接下来的工作

1. 配置 Qt 6.8.3 MSVC 套件，建立界面；通过 ControllerContract 基类接模拟控制器，不能直接维护另一套可变项目模型。
2. 用两套 DemoData 填列表、参数区、角点/重投影叠加、误差图和失败行；标题/状态保留 MOCK。按稳定 ID 做图表与图片联动。
3. 原图画布等比例显示，处理 BGR/RGB 与图像生命周期；若转 QImage，必要时 copy()。只读发布后不再改写缓冲。
4. C 控制器到位后替换模拟控制器，按钮和信号接口保持不变；真实去畸变通过 C 调 A，展示对应 newK/黑边含义。
5. 完成空/忙碌/成功/失败状态、高 DPI、主平台运行依赖和演示验证。

## 5. C 接下来的工作

1. 整合根 CMake，接入 calibration_core 和可选 calibration_mock；ControllerContract.hpp 由单一 AUTOMOC 目标生成元对象。先编译 Qt 契约，注册跨线程类型。
2. 实现 ProjectModel/CalibrationController/Worker，注入真实 `makeCalibrationEngine()`；先用模拟快照验证状态和显示，再对真实调用演示进度与错误。模拟库不是 Worker/Controller 实现。
3. 实现输入版本、单任务限制、检测取消和旧回调过滤；用 DemoData 复制/重绑版本构造结果→修改输入→结果失效场景。失败行不能进入标定输入。
4. 实现 ErrorEvaluator；以模拟点集和统计作校验。实现项目恢复、正式 YAML/CSV，与契约保持一致；持久化演示测试必须明确是模拟，不能混入真实项目结果。
5. 在 Ubuntu 同一提交实际构建运行，并记录编译器/依赖版本、命令、差异；与 A/B 联调模型、尺寸、中文路径与后台关闭行为。

## 6. 本轮检查边界

上传前检查包括正式算法/CLI 回归、双模型模拟数据一致性、干净源副本构建、上传候选文件和文档链接。Qt 套件未配置，因此 B/C Qt 契约与桌面构建尚未验证；Ubuntu 也未运行。真实双模型照片、独立留出实验与报告仍待采集后完成。不要把本轮源码交付标记为完整作业已验收。

本轮实际检查记录（2026-12-04）：

- 原工作目录：CTest **5/5 通过**，包含 demo_data、core_detection、core_calibration、core_undistort、cli_pipeline，约 3.25 秒。
- 仅复制 Git 提交候选文件（不带 .local/旧 build），使用已安装 OpenCV 依赖在新的构建目录配置编译：CTest **5/5 通过**，约 5.07 秒。该检查证明源码文件齐全，不表示电脑无需安装编译器/依赖。
- 在干净副本中实际运行 calibration_demo：两模型均为 4 张列表记录（3 成功+1 失败），逐图 RMS=0.625/1.25/1.875 px，总体约 1.35015 px，均保留 MOCK 标识。
- `tools/check-upload.py` 对 Git 候选、文件大小/类型、JSON 和相对文档链接检查通过；公开仓库素材仍只有来源/下载清单，原图未纳入提交范围。
- 干净副本、临时生成照片/输出和成功测试日志检查后删除；保留源码、主增量构建与后续需要的本机依赖。没有打包多份交接材料、创建 Git 提交或推送。

上传前最后执行：

```text
python tools/check-upload.py
git status --short
git add --dry-run .
```

确认列表后再使用 Git 客户端 stage/commit/push。提交消息可用 `feat: add core calibration and deterministic BC demo fixtures`。B/C 拉取后记录实际提交号，用它关联联调问题与构建记录；当前不虚构一个尚未创建的提交号。
