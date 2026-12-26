// Validate lens parameters and build model-specific maps to rectify images.

#include "Undistorter.hpp"

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

#include <cmath>
#include <algorithm>
#include <limits>
#include <utility>

namespace camcalib::detail
{
namespace
{
OperationError makeError(ErrorCode code, const std::string &message, const std::string &detail = {})
{
    return {code, message, std::nullopt, detail};
}

bool validCameraMatrix(const cv::Matx33d &matrix)
{
    for (double value : matrix.val)
    {
        if (!std::isfinite(value))
        {
            return false;
        }
    }

    // Both supported models require positive focal lengths, zero skew and row [0, 0, 1].
    return matrix(0, 0) > 0.0 && matrix(1, 1) > 0.0 && matrix(0, 1) == 0.0 && matrix(1, 0) == 0.0 &&
           matrix(2, 0) == 0.0 && matrix(2, 1) == 0.0 && matrix(2, 2) == 1.0;
}
} // namespace

Outcome<UndistortResult> undistortImage(const cv::Mat &image, const CalibrationSolution &solution,
                                        const UndistortOptions &options)
{
    if (image.empty() || image.dims != 2 || (image.type() != CV_8UC1 && image.type() != CV_8UC3))
    {
        return makeError(ErrorCode::InvalidImage, "需要非空的 8 位灰度或 BGR 原图");
    }
    // OpenCV remap requires both image dimensions to stay below the signed-short limit.
    if (image.cols >= std::numeric_limits<short>::max() ||
        image.rows >= std::numeric_limits<short>::max())
    {
        return makeError(ErrorCode::InvalidImage, "图像尺寸超出去畸变映射的支持范围");
    }
    if (solution.imageSize.width <= 0 || solution.imageSize.height <= 0)
    {
        return makeError(ErrorCode::InvalidResult, "标定结果的原图尺寸无效");
    }
    if (image.size() != solution.imageSize)
    {
        return makeError(ErrorCode::ImageSizeMismatch, "去畸变图片必须与标定分辨率一致");
    }
    if (!std::isfinite(options.fieldOfView) || options.fieldOfView < 0.0 ||
        options.fieldOfView > 1.0)
    {
        return makeError(ErrorCode::InvalidConfig, "视场参数必须是 [0, 1] 内的有限数值");
    }

    const auto model = solution.config.model;
    if (!std::isfinite(options.fisheyeScale) || options.fisheyeScale <= 0.0)
        return makeError(ErrorCode::InvalidConfig, "鱼眼缩放倍率必须为有限正数");
    if (model != LensModel::Pinhole && model != LensModel::Fisheye)
    {
        return makeError(ErrorCode::InvalidResult, "标定结果的镜头模型不受支持");
    }
    const std::size_t coefficientCount = model == LensModel::Pinhole ? 5 : 4;
    if (!validCameraMatrix(solution.K) || solution.D.size() != coefficientCount)
    {
        return makeError(ErrorCode::InvalidResult, "内参矩阵或畸变参数长度不符合模型约定");
    }
    for (double coefficient : solution.D)
    {
        if (!std::isfinite(coefficient))
        {
            return makeError(ErrorCode::InvalidResult, "畸变参数包含非有限数值");
        }
    }

    try
    {
        // Rectification uses intrinsics only; the controller checks result revision validity.
        const cv::Mat cameraMatrix(solution.K);
        const cv::Mat distortion(solution.D, true);
        const cv::Mat identity = cv::Mat::eye(3, 3, CV_64F);
        cv::Mat newCameraMatrix;
        cv::Mat mapX;
        cv::Mat mapY;

        if (model == LensModel::Pinhole)
        {
            // Larger alpha usually retains more field of view; keep the full output canvas.
            newCameraMatrix = cv::getOptimalNewCameraMatrix(cameraMatrix, distortion, image.size(),
                                                            options.fieldOfView, image.size());
            cv::initUndistortRectifyMap(cameraMatrix, distortion, identity, newCameraMatrix,
                                        image.size(), CV_32FC1, mapX, mapY);
        }
        else
        {
            // Use the fisheye model throughout; balance and pinhole alpha are not equivalent.
            cv::fisheye::estimateNewCameraMatrixForUndistortRectify(
                cameraMatrix, distortion, image.size(), identity, newCameraMatrix,
                options.fieldOfView, image.size(), 1.0);
            // Edge inversion can fail even when forward projection is well defined.
            // Fall back before interpolation: zero times NaN is still NaN.
            if (!validCameraMatrix(cv::Matx33d(newCameraMatrix)))
                newCameraMatrix = cameraMatrix.clone();
            // Prefer a central perspective view by default; the wide estimate may
            // expose poorly constrained outer regions of the fitted polynomial.
            for (int axis = 0; axis < 2; ++axis)
            {
                const double wide = newCameraMatrix.at<double>(axis, axis);
                const double narrow = std::max(wide, cameraMatrix.at<double>(axis, axis));
                newCameraMatrix.at<double>(axis, axis) =
                    narrow * (1 - options.fieldOfView) + wide * options.fieldOfView;
                newCameraMatrix.at<double>(axis, 2) =
                    cameraMatrix.at<double>(axis, 2) * (1 - options.fieldOfView) +
                    newCameraMatrix.at<double>(axis, 2) * options.fieldOfView;
            }
            // Scale focal lengths only: values above one zoom in around the principal point.
            newCameraMatrix.at<double>(0, 0) *= options.fisheyeScale;
            newCameraMatrix.at<double>(1, 1) *= options.fisheyeScale;
            cv::fisheye::initUndistortRectifyMap(cameraMatrix, distortion, identity,
                                                 newCameraMatrix, image.size(), CV_32FC1, mapX,
                                                 mapY);
        }

        const cv::Matx33d newK(newCameraMatrix);
        if (!validCameraMatrix(newK) || !cv::checkRange(mapX) || !cv::checkRange(mapY))
        {
            return makeError(ErrorCode::InvalidResult, "无法从当前参数生成有限、有效的去畸变映射");
        }

        // Inverse maps associate each output pixel with a source sampling position.
        // Bilinear interpolation uses black borders and writes an independent output buffer.
        cv::Mat output;
        cv::remap(image, output, mapX, mapY, cv::INTER_LINEAR, cv::BORDER_CONSTANT,
                  cv::Scalar::all(0));
        return UndistortResult{std::move(output), newK};
    }
    catch (const cv::Exception &exception)
    {
        return makeError(ErrorCode::InvalidResult, "OpenCV 无法完成当前参数的去畸变",
                         exception.what());
    }
}
} // namespace camcalib::detail
