// Declare the internal image-rectification operation for calibrated lens models.

#pragma once

#include "CalibrationContracts.hpp"

namespace camcalib::detail
{
/// Rectify an image at the calibration resolution using its matching lens model.
/// Return an independent output buffer and its new intrinsics, or a typed error.
/// Internal entry point: application code should call ICalibrationEngine::undistort().
Outcome<UndistortResult> undistortImage(const cv::Mat &image, const CalibrationSolution &solution,
                                        const UndistortOptions &options);
} // namespace camcalib::detail
