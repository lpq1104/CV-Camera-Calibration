// Validate observations and fit pinhole or fisheye intrinsics and board poses.

#include "CalibrationSolver.hpp"

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <utility>

namespace camcalib::detail
{
namespace
{
OperationError makeError(ErrorCode code, const std::string &message,
                         std::optional<ImageId> imageId = std::nullopt,
                         const std::string &detail = {})
{
    return {code, message, std::move(imageId), detail};
}

// Validate configuration and convert board spacing to mm exactly once.
// Keep the original display unit in the returned solution configuration.
Outcome<double> validateConfig(const CalibrationConfig &config)
{
    if ((config.pattern != PatternType::Checkerboard &&
         config.pattern != PatternType::AsymmetricCircles &&
         config.pattern != PatternType::SymmetricCircles) ||
        (config.solver.radialCoefficients != 2 && config.solver.radialCoefficients != 3))
        return makeError(ErrorCode::InvalidConfig,
                         "Unsupported pattern or radial coefficient count");
    if (config.model != LensModel::Pinhole && config.model != LensModel::Fisheye)
    {
        return makeError(ErrorCode::InvalidConfig, "不支持的镜头模型");
    }

    const auto pointCount = static_cast<std::int64_t>(config.innerCols) * config.innerRows;
    if (config.innerCols < 3 || config.innerRows < 3 ||
        pointCount > std::numeric_limits<int>::max())
    {
        return makeError(ErrorCode::InvalidConfig, "棋盘格内角点行列至少为 3，且总数不能溢出");
    }

    if (!std::isfinite(config.squareSize) || config.squareSize <= 0.0 ||
        config.solver.maxIterations <= 0 || !std::isfinite(config.solver.epsilon) ||
        config.solver.epsilon <= 0.0)
    {
        return makeError(ErrorCode::InvalidConfig, "方格边长和求解终止参数必须为有限正数");
    }

    double millimetersPerUnit = 0.0;
    switch (config.unit)
    {
    case LengthUnit::Millimeter:
        millimetersPerUnit = 1.0;
        break;
    case LengthUnit::Centimeter:
        millimetersPerUnit = 10.0;
        break;
    case LengthUnit::Meter:
        millimetersPerUnit = 1000.0;
        break;
    default:
        return makeError(ErrorCode::InvalidConfig, "不支持的长度单位");
    }

    const double squareSizeMm = config.squareSize * millimetersPerUnit;
    const double maxCoordinate = squareSizeMm * (std::max(config.innerCols, config.innerRows) - 1) *
                                 (config.pattern == PatternType::AsymmetricCircles ? 2.0 : 1.0);
    // Object points use float storage; reject coordinates that would overflow or underflow.
    if (!std::isfinite(maxCoordinate) || squareSizeMm < std::numeric_limits<float>::min() ||
        maxCoordinate > std::numeric_limits<float>::max())
    {
        return makeError(ErrorCode::InvalidConfig, "换算后的棋盘格坐标超出支持的数值范围");
    }

    return squareSizeMm;
}

// Require complete, uniquely identified views at one resolution before fitting.
std::optional<OperationError> validateViews(const std::vector<CalibrationView> &views,
                                            const CalibrationConfig &config)
{
    if (views.size() < 2)
    {
        return makeError(ErrorCode::InsufficientViews, "至少需要 2 张完整有效的标定视图");
    }

    const cv::Size imageSize = views.front().imageSize;
    const auto pointCount = static_cast<std::size_t>(config.innerCols) * config.innerRows;
    if (views.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) / pointCount)
    {
        return makeError(ErrorCode::InvalidPoints, "标定输入的总点数超出支持范围");
    }

    // Stable IDs preserve view-to-pose mapping; mixed resolutions require different intrinsics.
    std::unordered_set<ImageId> ids;
    for (const auto &view : views)
    {
        if (view.imageId.empty())
        {
            return makeError(ErrorCode::InvalidPoints, "参与标定的图片 ID 不能为空");
        }
        if (!ids.insert(view.imageId).second)
        {
            return makeError(ErrorCode::DuplicateImageId, "图片 ID 重复", view.imageId);
        }
        if (view.imageSize.width <= 0 || view.imageSize.height <= 0)
        {
            return makeError(ErrorCode::InvalidImage, "图片尺寸必须为正数", view.imageId);
        }
        if (view.imageSize != imageSize)
        {
            return makeError(ErrorCode::ImageSizeMismatch, "一次标定不能混合不同分辨率",
                             view.imageId);
        }
        if (view.observed.size() != pointCount)
        {
            return makeError(ErrorCode::InvalidPoints, "角点数量与棋盘格配置不一致", view.imageId);
        }

        for (const auto &point : view.observed)
        {
            if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x < 0.0f ||
                point.y < 0.0f || point.x >= imageSize.width || point.y >= imageSize.height)
            {
                return makeError(ErrorCode::InvalidPoints, "观测角点包含非有限值或越界坐标",
                                 view.imageId);
            }
        }

        // A negligible convex hull rejects collapsed or collinear observations.
        std::vector<cv::Point2f> hull;
        cv::convexHull(view.observed, hull);
        if (hull.size() < 3 || cv::contourArea(hull) <= 1e-6)
        {
            return makeError(ErrorCode::InvalidPoints, "角点退化为单点或直线，无法标定",
                             view.imageId);
        }
    }

    return std::nullopt;
}

std::vector<cv::Point3f> makeBoard(const CalibrationConfig &config, double squareSizeMm)
{
    std::vector<cv::Point3f> board;
    board.reserve(static_cast<std::size_t>(config.innerCols) * config.innerRows);
    // Row-major board coordinates must match detector order, with all points on Z = 0.
    // Asymmetric circle rows alternate a one-spacing horizontal offset: x = (2*c + r%2)*s.
    for (int row = 0; row < config.innerRows; ++row)
    {
        for (int col = 0; col < config.innerCols; ++col)
        {
            board.emplace_back(
                static_cast<float>(
                    (config.pattern == PatternType::AsymmetricCircles ? 2 * col + row % 2 : col) *
                    squareSizeMm),
                static_cast<float>(row * squareSizeMm), 0.0f);
        }
    }
    return board;
}

bool isFinite(const cv::Vec3d &value)
{
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}
} // namespace

Outcome<CalibrationSolution> solveCalibration(const std::vector<CalibrationView> &views,
                                              const CalibrationConfig &config)
{
    const auto checkedSize = validateConfig(config);
    if (const auto *error = std::get_if<OperationError>(&checkedSize))
    {
        return *error;
    }

    try
    {
        if (auto error = validateViews(views, config))
        {
            return *error;
        }

        const auto board = makeBoard(config, std::get<double>(checkedSize));
        // Reuse the same planar target geometry; each view has its own board-to-camera pose.
        const std::vector<std::vector<cv::Point3f>> objectPoints(views.size(), board);
        std::vector<std::vector<cv::Point2f>> imagePoints;
        imagePoints.reserve(views.size());
        for (const auto &view : views)
        {
            imagePoints.push_back(view.observed);
        }

        cv::Mat cameraMatrix = cv::Mat::eye(3, 3, CV_64F);
        const int coefficientCount = config.model == LensModel::Pinhole ? 5 : 4;
        cv::Mat distortion = cv::Mat::zeros(coefficientCount, 1, CV_64F);
        std::vector<cv::Vec3d> rotations;
        std::vector<cv::Vec3d> translations;
        const cv::TermCriteria criteria(cv::TermCriteria::COUNT | cv::TermCriteria::EPS,
                                        config.solver.maxIterations, config.solver.epsilon);

        // Match fitting and projection APIs to the lens model.
        // Pinhole D = [k1,k2,p1,p2,k3]; fisheye D = [k1,k2,k3,k4].
        double rms = 0.0;
        if (config.model == LensModel::Pinhole)
        {
            rms = cv::calibrateCamera(
                objectPoints, imagePoints, views.front().imageSize, cameraMatrix, distortion,
                rotations, translations,
                (config.solver.radialCoefficients == 2 ? cv::CALIB_FIX_K3 : 0) |
                    (config.solver.tangentialDistortion ? 0 : cv::CALIB_ZERO_TANGENT_DIST),
                criteria);
        }
        else
        {
            // Recompute extrinsics, reject ill-conditioned fits and enforce zero skew.
            const int flags = cv::fisheye::CALIB_RECOMPUTE_EXTRINSIC |
                              cv::fisheye::CALIB_CHECK_COND | cv::fisheye::CALIB_FIX_SKEW;
            try
            {
                rms = cv::fisheye::calibrate(objectPoints, imagePoints, views.front().imageSize,
                                             cameraMatrix, distortion, rotations, translations,
                                             flags, criteria);
            }
            catch (const cv::Exception &)
            {
                bool solved = false;
                double best = std::numeric_limits<double>::infinity();
                const auto size = views.front().imageSize;
                // If default initialization fails, try four focal-length seeds.
                // Keep every observation and all condition checks; retain the lowest finite RMS.
                for (double scale : {0.25, 0.5, 0.75, 1.0})
                {
                    cv::Mat k =
                        (cv::Mat_<double>(3, 3) << size.width * scale, 0, (size.width - 1) * 0.5, 0,
                         size.width * scale, (size.height - 1) * 0.5, 0, 0, 1);
                    cv::Mat d = cv::Mat::zeros(4, 1, CV_64F);
                    std::vector<cv::Vec3d> r, t;
                    try
                    {
                        double error = cv::fisheye::calibrate(
                            objectPoints, imagePoints, size, k, d, r, t,
                            flags | cv::fisheye::CALIB_USE_INTRINSIC_GUESS, criteria);
                        if (std::isfinite(error) && error < best && cv::checkRange(k) &&
                            cv::checkRange(d) && k.at<double>(0, 0) > 0 && k.at<double>(1, 1) > 0)
                        {
                            best = error;
                            cameraMatrix = k.clone();
                            distortion = d.clone();
                            rotations = r;
                            translations = t;
                            solved = true;
                        }
                    }
                    catch (const cv::Exception &)
                    {
                        // A failed seed does not invalidate the remaining initialization attempts.
                    }
                }
                if (!solved)
                    throw;
                rms = best;
            }
        }

        // Successful API return alone does not guarantee finite intrinsics or valid poses.
        if (!std::isfinite(rms) || rms < 0.0 || !cv::checkRange(cameraMatrix) ||
            !cv::checkRange(distortion) || cameraMatrix.at<double>(0, 0) <= 0.0 ||
            cameraMatrix.at<double>(1, 1) <= 0.0 || cameraMatrix.at<double>(2, 0) != 0.0 ||
            cameraMatrix.at<double>(2, 1) != 0.0 || cameraMatrix.at<double>(2, 2) != 1.0 ||
            distortion.total() != static_cast<std::size_t>(coefficientCount) ||
            rotations.size() != views.size() || translations.size() != views.size())
        {
            return makeError(ErrorCode::InvalidResult, "标定结果包含无效矩阵、误差或位姿数量");
        }

        CalibrationSolution solution;
        solution.config =
            config; // Preserve display units; translations inherit mm from the object points.
        solution.imageSize = views.front().imageSize;
        solution.K = cv::Matx33d(cameraMatrix);
        const cv::Mat flatDistortion = distortion.reshape(1, coefficientCount);
        for (int i = 0; i < coefficientCount; ++i)
        {
            solution.D.push_back(flatDistortion.at<double>(i, 0));
        }
        solution.openCvRmsPx = rms;
        solution.views.reserve(views.size());

        for (std::size_t i = 0; i < views.size(); ++i)
        {
            if (!isFinite(rotations[i]) || !isFinite(translations[i]))
            {
                return makeError(ErrorCode::InvalidResult, "标定位姿包含非有限值",
                                 views[i].imageId);
            }

            // Extrinsics satisfy X_camera = R * X_board + t; reject non-positive depth.
            cv::Matx33d rotationMatrix;
            cv::Rodrigues(rotations[i], rotationMatrix);
            for (const auto &point : board)
            {
                const auto cameraPoint =
                    rotationMatrix * cv::Vec3d(point.x, point.y, point.z) + translations[i];
                if (!isFinite(cameraPoint) || cameraPoint[2] <= 0.0)
                {
                    return makeError(ErrorCode::InvalidResult, "求解的棋盘格不在相机前方",
                                     views[i].imageId);
                }
            }

            std::vector<cv::Point2f> projected;
            if (config.model == LensModel::Pinhole)
            {
                cv::projectPoints(board, rotations[i], translations[i], cameraMatrix, distortion,
                                  projected);
            }
            else
            {
                cv::fisheye::projectPoints(board, projected, rotations[i], translations[i],
                                           cameraMatrix, distortion);
            }
            if (projected.size() != board.size())
            {
                return makeError(ErrorCode::InvalidResult, "重投影点数量不一致", views[i].imageId);
            }
            for (const auto &point : projected)
            {
                // Fitted projections may lie outside the image, but must remain finite.
                if (!std::isfinite(point.x) || !std::isfinite(point.y))
                {
                    return makeError(ErrorCode::InvalidResult, "重投影包含非有限坐标",
                                     views[i].imageId);
                }
            }

            solution.views.push_back({views[i].imageId, rotations[i], translations[i],
                                      views[i].observed, std::move(projected)});
        }

        // The application assigns result IDs/revisions and independently aggregates residuals.
        return solution;
    }
    catch (const cv::Exception &exception)
    {
        // Convert OpenCV exceptions to typed errors while preserving diagnostic details.
        return makeError(ErrorCode::CalibrationFailed,
                         "OpenCV 标定失败，请检查视图覆盖、点序和求解条件", std::nullopt,
                         exception.what());
    }
}
} // namespace camcalib::detail
