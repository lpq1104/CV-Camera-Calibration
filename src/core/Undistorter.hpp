#pragma once

#include "CalibrationContracts.hpp"

namespace camcalib::detail
{
// 内部实现入口；应用层继续通过 ICalibrationEngine 调用。
Outcome<UndistortResult> undistortImage(
    const cv::Mat& image, const CalibrationSolution& solution,
    const UndistortOptions& options);
}
