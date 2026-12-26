// Declare the internal calibration solver and its coordinate and unit conventions.

#pragma once

#include "CalibrationContracts.hpp"

namespace camcalib::detail
{
/// Fit intrinsics, distortion and per-view poses after validating all observations.
/// Object points and returned translations use mm; image points and RMS use pixels.
/// Internal entry point: application code should call ICalibrationEngine::calibrate().
Outcome<CalibrationSolution> solveCalibration(const std::vector<CalibrationView> &views,
                                              const CalibrationConfig &config);
} // namespace camcalib::detail
