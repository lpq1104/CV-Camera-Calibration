# 标定数据

更新：2026-12-18。当前以课堂演示和前端细化为优先。

| 数据组 | 设备 / 模型 | 图片及尺寸 | 方格实测边长 |
|---|---|---|---|
| normal/1～13.jpg | iPhone 15 Pro / 普通 | 13 张，1280×1280 | 21.4 mm |
| birdeye/actualdata | 杰锐微通 HF900 / 鱼眼，与备用组同设备 | WIN_1～6.jpg，1920×1080 | 21.4 mm（用户确认） |
| birdeye/sparedata_birdeye | 杰锐微通 HF900 / 鱼眼 | 45 张，640×480 | 50 mm（原组记录） |
| normal/board_*.jpg | 来源用途暂未指定 | board_1、2 为 1707×1280；board_3 为 1280×960 | 不自动套用其他组 |

以上已检测图片均按 9×6 内角点。设备相同不代表不同分辨率可共用 K；actualdata 与备用组分开标定，方格边长也分别设置。界面支持自定义边长和 mm/cm/m 单位，不将 21.4 写死为算法默认值。

normal 原 13 张已确认同一镜头/倍率、无裁剪缩放，固定清单 data/normal-validation-v1.json 分为 10 张训练、3 张留出。实验程序现在只使用清单图片并提示忽略额外 JPG，可直接使用当前 normal 目录；新增 board 图片不会进入拟合。普通实拍纸张翘曲，适合功能演示，不能作为高精度证据。

## 演示可用性

- normal：已有检测、标定、去畸变、YAML/CSV 和项目恢复结果，见[普通相机实验](../docs/普通相机实验.md)。
- actualdata：6/6 检出角点，但按鱼眼、9×6、21.4 mm 求解时报 CALIB_CHECK_COND / Ill-conditioned matrix for input array 2，尚不可保证现场成功标定。
- 备用组：当前源码按鱼眼、9×6、50 mm 运行成功，45/45 有效，训练 RMS 0.554249878 px，45 张去畸变输出在 build/fisheye-spare-demo。可作课堂鱼眼演示素材；不是独立留出实验。

2026-12-21 更新：鱼眼自动初始化失败后增加焦距多初值重试，保留 CALIB_CHECK_COND 和全部视图。actualdata 按 9×6、21.4 mm 已成功标定，6/6 参与，训练 RMS 0.574799 px；Standard 同组训练 RMS 0.586399 px。上述初始化失败记录为修复前结果。旧版比对输出已清理，最新鱼眼质量示例见 build/fisheye-quality-high。训练误差不代表独立留出精度或图像边缘外推质量。
