#pragma once

#include "CalibrationContracts.hpp"

namespace camcalib::demo
{
// 仅供 B/C 联调的模拟数据；画布不是实拍图，不应送入真实角点检测。
struct DemoData
{
    bool simulated = true;
    bool openCvRmsMeasured = false;
    std::string banner;
    CalibrationResult result;
    std::vector<ImageRecord> images;
    std::vector<cv::Mat> canvases; // 与 images 同序，每次工厂调用都创建独立缓冲。
    std::vector<DetectionResult> detections;
    OperationError detectionFailure;
};

DemoData makeDemoData(LensModel model);
}
