#include "CalibrationContracts.hpp"

#include <opencv2/calib3d.hpp>

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

// Define independent synthetic camera ground truth to verify parameter recovery, unrelated to the supplied photographs.
const cv::Matx33d knownK(750.0, 0.0, 640.0, 0.0, 760.0, 480.0, 0.0, 0.0, 1.0);

std::vector<double> knownDistortion(camcalib::LensModel model)
{
    if (model == camcalib::LensModel::Pinhole)
    {
        return {-0.12, 0.03, 0.001, -0.002, -0.004};
    }
    return {-0.04, 0.008, -0.002, 0.0003};
}

std::vector<cv::Point3f> knownBoard()
{
    std::vector<cv::Point3f> board;
    for (int row = 0; row < 6; ++row)
    {
        for (int col = 0; col < 9; ++col)
        {
            board.emplace_back(30.0f * col, 30.0f * row, 0.0f);
        }
    }
    return board;
}

cv::Vec3d knownRotation(int index)
{
    return {-0.35 + 0.13 * (index % 6), -0.4 + 0.15 * (index % 5), 0.04 * (index % 3)};
}

cv::Vec3d knownTranslation(int index)
{
    return {-230.0 + 65.0 * (index % 5), -180.0 + 65.0 * (index % 4), 520.0 + 55.0 * (index % 6)};
}

std::vector<cv::Point2f> projectKnown(camcalib::LensModel model,
                                     const cv::Vec3d& rotation, const cv::Vec3d& translation)
{
    std::vector<cv::Point2f> points;
    const cv::Mat distortion(knownDistortion(model), true);
    if (model == camcalib::LensModel::Pinhole)
    {
        cv::projectPoints(knownBoard(), rotation, translation, knownK, distortion, points);
    }
    else
    {
        cv::fisheye::projectPoints(knownBoard(), points, rotation, translation, knownK, distortion);
    }
    return points;
}

std::vector<camcalib::CalibrationView> makeViews(camcalib::LensModel model)
{
    // Generate views at varied distances, tilts and positions to test calibration beyond frontal poses.
    std::vector<camcalib::CalibrationView> views;
    for (int i = 0; i < 16; ++i)
    {
        views.push_back({"view-" + std::to_string(i), {1280, 960},
                         projectKnown(model, knownRotation(i), knownTranslation(i))});
    }
    return views;
}

camcalib::CalibrationSolution solve(const camcalib::ICalibrationEngine& engine,
                                   const std::vector<camcalib::CalibrationView>& views,
                                   const camcalib::CalibrationConfig& config)
{
    auto result = engine.calibrate(views, config);
    if (const auto* error = std::get_if<camcalib::OperationError>(&result))
    {
        throw std::runtime_error(error->message + ": " + error->detail);
    }
    return std::get<camcalib::CalibrationSolution>(result);
}

void testRecovery(const camcalib::ICalibrationEngine& engine, camcalib::LensModel model)
{
    const auto views = makeViews(model);
    // Express the same 30 mm board in mm, cm and m; solved translations must always use mm.
    for (auto unit : {camcalib::LengthUnit::Millimeter,
                     camcalib::LengthUnit::Centimeter, camcalib::LengthUnit::Meter})
    {
        camcalib::CalibrationConfig config;
        config.model = model;
        config.unit = unit;
        config.squareSize = unit == camcalib::LengthUnit::Millimeter ? 30.0 :
                            unit == camcalib::LengthUnit::Centimeter ? 3.0 : 0.03;
        const auto result = solve(engine, views, config);
        require(result.imageSize == cv::Size(1280, 960), "image size not preserved");
        require(result.config.squareSize == config.squareSize && result.config.unit == unit,
                "display unit not preserved");
        require(result.resultId.empty() && result.inputRevision == 0, "C-owned identity was assigned by A");
        require(result.D.size() == (model == camcalib::LensModel::Pinhole ? 5u : 4u), "wrong model D length");
        require(cv::norm(cv::Mat(result.K), cv::Mat(knownK), cv::NORM_INF) < 0.02, "intrinsic recovery");
        require(result.openCvRmsPx < 0.001, "noiseless synthetic RMS too large");
        require(result.views.size() == views.size(), "view count changed");

        double squaredError = 0.0;
        std::size_t pointCount = 0;
        for (std::size_t i = 0; i < views.size(); ++i)
        {
            const auto& output = result.views[i];
            require(output.imageId == views[i].imageId && output.observed == views[i].observed,
                    "observation ordering or ID changed");
            require(output.projected.size() == 54, "missing projections");
            require(cv::norm(output.tvecMm - knownTranslation(static_cast<int>(i))) < 0.05,
                    "translation not in mm or board axes swapped");
            require(cv::norm(output.rvec - knownRotation(static_cast<int>(i))) < 0.001,
                    "rotation or board coordinates incorrect");
            for (std::size_t j = 0; j < output.observed.size(); ++j)
            {
                const auto delta = output.observed[j] - output.projected[j];
                squaredError += delta.dot(delta);
                ++pointCount;
            }
        }
        // Compute RMS from squared residuals across all points, rather than averaging per-view RMS or dividing L2 by point count.
        const double pointRms = std::sqrt(squaredError / pointCount);
        require(std::abs(pointRms - result.openCvRmsPx) < 1e-4, "RMS definition or projection model mismatch");

        // Validate K/D with synthetic poses excluded from fitting, beyond checking training-view residuals.
        const cv::Vec3d rotation(0.21, -0.28, 0.07);
        const cv::Vec3d translation(-150.0, -85.0, 590.0);
        std::vector<cv::Point2f> heldOut;
        const cv::Mat distortion(result.D, true);
        if (model == camcalib::LensModel::Pinhole)
        {
            cv::projectPoints(knownBoard(), rotation, translation, result.K, distortion, heldOut);
        }
        else
        {
            cv::fisheye::projectPoints(knownBoard(), heldOut, rotation, translation, result.K, distortion);
        }
        require(cv::norm(heldOut, projectKnown(model, rotation, translation), cv::NORM_INF) < 0.02,
                "held-out synthetic projection mismatch");

        std::cout << (model == camcalib::LensModel::Pinhole ? "pinhole" : "fisheye")
                  << " unit=" << static_cast<int>(unit) << " rms=" << result.openCvRmsPx
                  << " independent_rms=" << pointRms << '\n';
    }

    // Reordered views must preserve ID-to-pose correspondence and leave caller-owned observations unchanged.
    auto reordered = views;
    std::swap(reordered.front(), reordered.back());
    camcalib::CalibrationConfig config;
    config.model = model;
    config.squareSize = 30.0;
    const auto result = solve(engine, reordered, config);
    require(result.views.front().imageId == "view-15" && reordered.front().observed == views.back().observed,
            "input mutation or view mapping mismatch");

    auto noisy = views;
    cv::RNG random(12345); // Fix the random seed for reproducible noisy-input tests.
    for (auto& view : noisy)
    {
        for (auto& p : view.observed)
        {
            p.x += static_cast<float>(random.gaussian(0.1));
            p.y += static_cast<float>(random.gaussian(0.1));
        }
    }
    const auto noisyResult = solve(engine, noisy, config);
    require(noisyResult.openCvRmsPx > 0.05 && noisyResult.openCvRmsPx < 0.3, "noisy solve RMS");
}

void testTwoViews(const camcalib::ICalibrationEngine& engine, camcalib::LensModel model)
{
    const auto views = makeViews(model);
    camcalib::CalibrationConfig config;
    config.model = model;
    config.squareSize = 30.0;
    // Two distinct tilts must reach the solver and recover the synthetic camera.
    const auto result = solve(engine, {views[0], views[9]}, config);
    require(result.views.size() == 2, "two-view solve lost observations");
    require(result.views[0].imageId == views[0].imageId &&
            result.views[1].imageId == views[9].imageId, "two-view ID mapping mismatch");
    require(result.openCvRmsPx < 0.001, "two-view synthetic RMS too large");
    require(cv::norm(cv::Mat(result.K), cv::Mat(knownK), cv::NORM_INF) < 0.1,
            "two-view intrinsic recovery");
}

void testInvalidInput(const camcalib::ICalibrationEngine& engine)
{
    using camcalib::ErrorCode;
    const auto validViews = makeViews(camcalib::LensModel::Pinhole);
    camcalib::CalibrationConfig validConfig;
    validConfig.squareSize = 30.0;
    // Check error types and associated image IDs for invalid inputs, beyond checking failure alone.
    auto expect = [&](const std::vector<camcalib::CalibrationView>& views,
                      const camcalib::CalibrationConfig& config, ErrorCode code,
                      std::optional<std::string> imageId = std::nullopt)
    {
        const auto result = engine.calibrate(views, config);
        require(std::holds_alternative<camcalib::OperationError>(result), "invalid input succeeded");
        const auto& error = std::get<camcalib::OperationError>(result);
        require(error.code == code && error.imageId == imageId && !error.message.empty(), "wrong error metadata");
    };

    expect({}, validConfig, ErrorCode::InsufficientViews);
    expect({validViews[0]}, validConfig, ErrorCode::InsufficientViews);
    for (double size : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::infinity(), 1e-300, 1e300})
    {
        auto config = validConfig;
        config.squareSize = size;
        expect(validViews, config, ErrorCode::InvalidConfig);
    }
    auto config = validConfig;
    config.innerCols = 2;
    expect(validViews, config, ErrorCode::InvalidConfig);
    config = validConfig;
    config.innerRows = std::numeric_limits<int>::max();
    expect(validViews, config, ErrorCode::InvalidConfig);
    config = validConfig;
    config.unit = static_cast<camcalib::LengthUnit>(99);
    expect(validViews, config, ErrorCode::InvalidConfig);
    config = validConfig;
    config.model = static_cast<camcalib::LensModel>(99);
    expect(validViews, config, ErrorCode::InvalidConfig);
    config = validConfig;
    config.solver.maxIterations = 0;
    expect(validViews, config, ErrorCode::InvalidConfig);
    for (double epsilon : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity()})
    {
        config = validConfig;
        config.solver.epsilon = epsilon;
        expect(validViews, config, ErrorCode::InvalidConfig);
    }

    auto views = validViews;
    views[1].imageId = views[0].imageId;
    expect(views, validConfig, ErrorCode::DuplicateImageId, views[1].imageId);
    views = validViews;
    views[1].imageId.clear();
    expect(views, validConfig, ErrorCode::InvalidPoints);
    views = validViews;
    views[1].imageSize.width = 640;
    expect(views, validConfig, ErrorCode::ImageSizeMismatch, views[1].imageId);
    views = validViews;
    views[1].imageSize.width = 0;
    expect(views, validConfig, ErrorCode::InvalidImage, views[1].imageId);
    views = validViews;
    views[1].observed.pop_back();
    expect(views, validConfig, ErrorCode::InvalidPoints, views[1].imageId);
    for (float x : {-1.0f, 1280.0f, std::numeric_limits<float>::quiet_NaN(),
                    std::numeric_limits<float>::infinity()})
    {
        views = validViews;
        views[1].observed[0].x = x;
        expect(views, validConfig, ErrorCode::InvalidPoints, views[1].imageId);
    }
    views = validViews;
    for (std::size_t i = 0; i < views[1].observed.size(); ++i)
    {
        views[1].observed[i] = {static_cast<float>(i), 100.0f};
    }
    expect(views, validConfig, ErrorCode::InvalidPoints, views[1].imageId);
}
} // namespace

int main()
{
    try
    {
        const auto engine = camcalib::makeCalibrationEngine();
        testRecovery(*engine, camcalib::LensModel::Pinhole);
        testRecovery(*engine, camcalib::LensModel::Fisheye);
        testTwoViews(*engine, camcalib::LensModel::Pinhole);
        testTwoViews(*engine, camcalib::LensModel::Fisheye);
        testInvalidInput(*engine);
        std::cout << "PASS: both models, mm/cm/m, poses, projections, noisy/held-out synthetic data, invalid inputs\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
