#pragma once
#include "CalibrationContracts.hpp"
namespace camcalib {
Outcome<ErrorSummary> evaluateErrors(const std::vector<ViewProjection>& views);
}
