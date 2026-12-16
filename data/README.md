# 当前标定数据

2026-12-16：负责人确认使用当前 normal 和 birdeye 数据替代旧的 cvbook 数据获取方案。旧下载脚本和清单的删除属于已有修改，本次不提交 Git。

| 数据组 | 用户指定的模型 | 图片数量 | 全组分辨率 | 抽样文件 | 抽样检测 |
|---|---|---:|---|---|---|
| normal | 普通相机 | 13 | 1280×1280 | normal/1.jpg | 成功，9×6=54 个内角点 |
| birdeye | 鱼眼相机 | 45 | 640×480 | birdeye/0.jpg | 成功，9×6=54 个内角点 |

抽样由当前源码新编译的 calibration_detect_cli 执行，退出码均为 0；两张图片也已人工查看。图像可读且抽样角点可检测，不代表全组均通过检测、覆盖充分或已完成正式标定。

负责人补充：normal 使用 iPhone 15 Pro，方格边长为 21.4 mm；当前 birdeye 使用杰锐微通 HF900，方格边长为 50 mm，但后续将替换，最终数据边长需重新确认。手机镜头/倍率及图片缩放裁剪情况仍待确认。1080p 是设备分辨率描述，当前鱼眼文件实际为 640×480，不将其当作传感器像元尺寸。棋盘格参数目前仅通过两张样本验证，正式实验前应核查整组。

后续还需记录剔除原因，固定拟合与留出清单，分别完成双模型真实标定、去畸变示例与独立验证。应检查标定板平整度；纸张翘曲可能影响平面模型精度。

Windows 抽样复现（从仓库根目录执行）：

```powershell
$env:PATH = "$((Get-Location).Path)/.local/opencv-4.10.0-install/x64/vc17/bin;$env:PATH"
& './build/verification-core/Release/calibration_detect_cli.exe' './data/normal/1.jpg'
& './build/verification-core/Release/calibration_detect_cli.exe' './data/birdeye/0.jpg'
```
