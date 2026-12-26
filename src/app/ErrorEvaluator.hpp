// Declare independent reprojection-error evaluation for calibration views.

#pragma once
#include "CalibrationContracts.hpp"
namespace camcalib
{
/// Compute per-view and pooled RMS of 2D reprojection distances in pixels.
/// Require unique IDs, nonempty aligned point pairs and finite coordinates.
Outcome<ErrorSummary> evaluateErrors(const std::vector<ViewProjection> &views);
} // namespace camcalib
