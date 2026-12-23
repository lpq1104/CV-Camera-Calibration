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
OperationError makeError(ErrorCode code, const std::string& message,
                         const std::string& detail = {})
{
    return {code, message, std::nullopt, detail};
}

bool validCameraMatrix(const cv::Matx33d& matrix)
{
    for (double value : matrix.val)
    {
        if (!std::isfinite(value))
        {
            return false;
        }
    }

    // v1 的两种模型均使用零 skew，最后一行为 [0, 0, 1]。
    return matrix(0, 0) > 0.0 && matrix(1, 1) > 0.0 &&
           matrix(0, 1) == 0.0 && matrix(1, 0) == 0.0 &&
           matrix(2, 0) == 0.0 && matrix(2, 1) == 0.0 && matrix(2, 2) == 1.0;
}
} // namespace

Outcome<UndistortResult> undistortImage(
    const cv::Mat& image, const CalibrationSolution& solution,
    const UndistortOptions& options)
{
    if (image.empty() || image.dims != 2 ||
        (image.type() != CV_8UC1 && image.type() != CV_8UC3))
    {
        return makeError(ErrorCode::InvalidImage, "需要非空的 8 位灰度或 BGR 原图");
    }
    // OpenCV remap 内部使用短整数坐标，不能接收此上限及以上的图像尺寸。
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
    if (!std::isfinite(options.fieldOfView) ||
        options.fieldOfView < 0.0 || options.fieldOfView > 1.0)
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
        // 只读取有效内参；项目是否过期、能否预览由 C 的控制器判定。
        const cv::Mat cameraMatrix(solution.K);
        const cv::Mat distortion(solution.D, true);
        const cv::Mat identity = cv::Mat::eye(3, 3, CV_64F);
        cv::Mat newCameraMatrix;
        cv::Mat mapX;
        cv::Mat mapY;

        if (model == LensModel::Pinhole)
        {
            // alpha 越大通常保留越多视场；不使用有效 ROI 裁切输出。
            newCameraMatrix = cv::getOptimalNewCameraMatrix(
                cameraMatrix, distortion, image.size(), options.fieldOfView, image.size());
            cv::initUndistortRectifyMap(cameraMatrix, distortion, identity,
                                        newCameraMatrix, image.size(), CV_32FC1, mapX, mapY);
        }
        else
        {
            // 鱼眼必须使用对应模型；balance 与普通 alpha 并不具有相同数值含义。
            cv::fisheye::estimateNewCameraMatrixForUndistortRectify(
                cameraMatrix, distortion, image.size(), identity, newCameraMatrix,
                options.fieldOfView, image.size(), 1.0);
            // Edge inversion can fail even when forward projection is well defined.
            // Fall back before interpolation: zero times NaN is still NaN.
            if (!validCameraMatrix(cv::Matx33d(newCameraMatrix)))
                newCameraMatrix = cameraMatrix.clone();
            // Prefer a central perspective view by default; the wide estimate may
            // expose poorly constrained outer regions of the fitted polynomial.
            for (int axis=0;axis<2;++axis) {
                const double wide=newCameraMatrix.at<double>(axis,axis);
                const double narrow=std::max(wide,cameraMatrix.at<double>(axis,axis));
                newCameraMatrix.at<double>(axis,axis)=narrow*(1-options.fieldOfView)+wide*options.fieldOfView;
                newCameraMatrix.at<double>(axis,2)=cameraMatrix.at<double>(axis,2)*(1-options.fieldOfView)+newCameraMatrix.at<double>(axis,2)*options.fieldOfView;
            }
            newCameraMatrix.at<double>(0,0) *= options.fisheyeScale;
            newCameraMatrix.at<double>(1,1) *= options.fisheyeScale;
            cv::fisheye::initUndistortRectifyMap(cameraMatrix, distortion, identity,
                                                 newCameraMatrix, image.size(), CV_32FC1, mapX, mapY);
        }

        const cv::Matx33d newK(newCameraMatrix);
        if (!validCameraMatrix(newK) || !cv::checkRange(mapX) || !cv::checkRange(mapY))
        {
            return makeError(ErrorCode::InvalidResult, "无法从当前参数生成有限、有效的去畸变映射");
        }

        // 映射是“输出像素 -> 原图采样位置”；越界位置填黑，输出使用独立缓冲。
        cv::Mat output;
        cv::remap(image, output, mapX, mapY, cv::INTER_LINEAR,
                  cv::BORDER_CONSTANT, cv::Scalar::all(0));
        return UndistortResult{std::move(output), newK};
    }
    catch (const cv::Exception& exception)
    {
        return makeError(ErrorCode::InvalidResult, "OpenCV 无法完成当前参数的去畸变", exception.what());
    }
}
} // namespace camcalib::detail
