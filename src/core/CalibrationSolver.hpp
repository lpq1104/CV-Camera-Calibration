#pragma once

#include "CalibrationContracts.hpp"

namespace camcalib::detail
{
// 算法内部入口；C 应通过 ICalibrationEngine 调用，不直接依赖此头文件。
Outcome<CalibrationSolution> solveCalibration(
    const std::vector<CalibrationView>& views,
    const CalibrationConfig& config);
}
