// Generate deterministic synthetic calibration results and canvases for demos and tests.

#include "DemoData.hpp"

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

#include <cmath>
#include <stdexcept>

namespace camcalib::demo
{
DemoData makeDemoData(LensModel model)
{
    if (model != LensModel::Pinhole && model != LensModel::Fisheye)
    {
        throw std::invalid_argument("Demo model must be Pinhole or Fisheye");
    }

    DemoData data;
    const std::string prefix = model == LensModel::Pinhole ? "MOCK-pinhole-" : "MOCK-fisheye-";
    data.banner = "MOCK / SIMULATED - not a measured calibration";
    auto& solution = data.result.solution;
    solution.resultId = prefix + "result";
    solution.inputRevision = 1; // Demo revision; production revision assignment belongs to the controller.
    solution.config.model = model;
    solution.config.squareSize = 30.0;
    solution.imageSize = {640, 480};
    solution.K = {400, 0, 320, 0, 410, 240, 0, 0, 1};
    solution.D = model == LensModel::Pinhole
        ? std::vector<double>{-0.12, 0.03, 0.001, -0.002, -0.004}
        : std::vector<double>{-0.04, 0.008, -0.002, 0.0003};
    const cv::Mat distortion(solution.D, true);
    std::vector<cv::Point3f> board;
    for (int row = 0; row < 6; ++row)
    {
        for (int col = 0; col < 9; ++col)
        {
            board.emplace_back(30.0f * col, 30.0f * row, 0.0f);
        }
    }

    double totalSquared = 0.0;
    std::uint64_t totalPoints = 0;
    for (int i = 0; i < 3; ++i)
    {
        ViewProjection view;
        view.imageId = prefix + std::to_string(i + 1);
        view.rvec = {0.12 * i, -0.15 + 0.1 * i, 0.03 * i};
        view.tvecMm = {-110.0 + 20.0 * i, -75.0 + 10.0 * i, 450.0 + 40.0 * i};
        if (model == LensModel::Pinhole)
        {
            cv::projectPoints(board, view.rvec, view.tvecMm, solution.K, distortion, view.projected);
        }
        else
        {
            cv::fisheye::projectPoints(board, view.projected, view.rvec, view.tvecMm, solution.K, distortion);
        }
        view.observed = view.projected;
        cv::Mat canvas(solution.imageSize, CV_8UC3, cv::Scalar::all(240));
        cv::putText(canvas, "MOCK - preview canvas", {15, 30}, cv::FONT_HERSHEY_SIMPLEX,
                    0.6, {40, 40, 40}, 1, cv::LINE_AA);
        double squared = 0.0;
        for (std::size_t j = 0; j < view.observed.size(); ++j)
        {
            // Use 3:4 offsets for hand-checkable residuals; per-view RMS is 0.625/1.25/1.875 px.
            view.observed[j] += cv::Point2f(3.0f * (i + 1) / 8.0f, 4.0f * (i + 1) / 8.0f);
            const auto delta = view.observed[j] - view.projected[j];
            squared += delta.dot(delta);
            cv::circle(canvas, view.projected[j], 2, {40, 40, 40}, cv::FILLED);
        }
        const auto count = static_cast<std::uint64_t>(view.observed.size());
        data.result.errors.perView.push_back({view.imageId, count, std::sqrt(squared / count)});
        totalSquared += squared;
        totalPoints += count;
        data.images.push_back({view.imageId, {}, solution.imageSize, true, DetectionState::Success});
        data.canvases.push_back(canvas);
        data.detections.push_back({view.imageId, solution.imageSize, view.observed});
        solution.views.push_back(std::move(view));
    }
    data.result.errors.overallRmsPx = std::sqrt(totalSquared / totalPoints);
    // Preserve field compatibility; this synthetic residual is not a measured calibrateCamera return value.
    solution.openCvRmsPx = data.result.errors.overallRmsPx;

    const auto failedId = prefix + "failed";
    data.images.push_back({failedId, {}, solution.imageSize, false, DetectionState::Failed});
    cv::Mat failedCanvas(solution.imageSize, CV_8UC3, cv::Scalar::all(220));
    cv::putText(failedCanvas, "MOCK - detection failed", {15, 30}, cv::FONT_HERSHEY_SIMPLEX,
                0.6, {0, 0, 180}, 1, cv::LINE_AA);
    data.canvases.push_back(failedCanvas);
    data.detectionFailure = {ErrorCode::CornersNotFound, "模拟：未检测到完整棋盘格", failedId, "MOCK failure"};
    return data;
}
}
