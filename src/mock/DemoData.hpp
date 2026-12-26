// Define the demo-data bundle and its synthetic calibration-data factory.

#pragma once

#include "CalibrationContracts.hpp"

namespace camcalib::demo
{
// Simulated data for UI development and tests; canvases are not detector inputs.
struct DemoData
{
    bool simulated = true;
    bool openCvRmsMeasured = false;
    std::string banner;
    CalibrationResult result;
    std::vector<ImageRecord> images;
    std::vector<cv::Mat> canvases; // Match images order; each factory call creates independent buffers.
    std::vector<DetectionResult> detections;
    OperationError detectionFailure;
};

DemoData makeDemoData(LensModel model);
}
