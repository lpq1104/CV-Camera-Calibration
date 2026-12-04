#include "CalibrationContracts.hpp"
#include "CalibrationSolver.hpp"
#include "Undistorter.hpp"
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace camcalib {
namespace {
OperationError error(ErrorCode code, const std::string& message,
                     const ImageId& id, const std::string& detail = {}) {
    return {code, message, id.empty() ? std::nullopt : std::optional<ImageId>(id), detail};
}
class CalibrationEngine final : public ICalibrationEngine {
public:
    Outcome<DetectionResult> detect(const ImageId& id, const cv::Mat& image,
                                   const CalibrationConfig& config) const override {
        if (id.empty()) return error(ErrorCode::InvalidConfig, "图片 ID 不能为空", id);
        // 检测只依赖行列和模型，不要求已知方格尺寸或求解器参数。
        if (config.innerCols < 3 || config.innerRows < 3)
            return error(ErrorCode::InvalidConfig, "内角点列数和行数均须至少为 3", id);
        if (config.model != LensModel::Pinhole && config.model != LensModel::Fisheye)
            return error(ErrorCode::InvalidConfig, "不支持的镜头模型", id);
        const auto count = static_cast<std::int64_t>(config.innerCols) * config.innerRows;
        if (count > std::numeric_limits<int>::max())
            return error(ErrorCode::InvalidConfig, "棋盘格内角点数量超出支持范围", id);
        if (image.empty() || image.dims != 2 ||
            (image.type() != CV_8UC1 && image.type() != CV_8UC3))
            return error(ErrorCode::InvalidImage, "需要非空的 8 位灰度或 BGR 原图", id);
        if (config.innerCols >= image.cols || config.innerRows >= image.rows ||
            static_cast<std::uint64_t>(count) > image.total())
            return error(ErrorCode::InvalidConfig, "内角点数量与图片尺寸不相容", id);
        try {
            // 灰度输入也复制一份，兼容非连续 ROI，并保证不改写调用方原图。
            cv::Mat gray;
            if (image.channels() == 3) cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
            else gray = image.clone();
            const cv::Size pattern(config.innerCols, config.innerRows);
            std::vector<cv::Point2f> corners;
            bool found = cv::findChessboardCorners(gray, pattern, corners,
                cv::CALIB_CB_ADAPTIVE_THRESH | cv::CALIB_CB_NORMALIZE_IMAGE);
            bool sectorBased = false;
            if (!found) {
                corners.clear();
                // 传统检测失败时使用更稳健的 SB；其输出已具备亚像素精度，不重复细化。
                found = cv::findChessboardCornersSB(gray, pattern, corners,
                    cv::CALIB_CB_NORMALIZE_IMAGE | cv::CALIB_CB_EXHAUSTIVE | cv::CALIB_CB_ACCURACY);
                sectorBased = found;
            }
            if (!found || corners.size() != static_cast<std::size_t>(count))
                return error(ErrorCode::CornersNotFound, "未检测到完整棋盘格，请检查行列设置、清晰度与遮挡", id);
            // 根据图像尺寸限制优化窗口，避免小图导致 OpenCV 窗口尺寸异常。
            const int radius = std::min(11, (std::min(gray.rows, gray.cols) - 5) / 2);
            if (radius < 1)
                return error(ErrorCode::InvalidImage, "图片太小，无法进行亚像素优化", id);
            if (!sectorBased)
                cv::cornerSubPix(gray, corners, {radius, radius}, {-1,-1},
                    {cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 30, 0.01});
            for (const auto& p : corners) {
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.x < 0 || p.y < 0 ||
                    p.x >= image.cols || p.y >= image.rows)
                    return error(ErrorCode::InvalidPoints, "检测产生了无效或越界角点", id);
            }
            return DetectionResult{id, image.size(), std::move(corners)};
        } catch (const cv::Exception& exception) {
            return error(ErrorCode::InvalidImage, "OpenCV 无法完成角点检测", id, exception.what());
        }
    }
    Outcome<CalibrationSolution> calibrate(
        const std::vector<CalibrationView>& views,
        const CalibrationConfig& config) const override
    {
        // 具体求解放在独立文件，保持检测逻辑与标定逻辑各自清晰。
        return detail::solveCalibration(views, config);
    }
    Outcome<UndistortResult> undistort(
        const cv::Mat& image, const CalibrationSolution& solution,
        const UndistortOptions& options) const override
    {
        return detail::undistortImage(image, solution, options);
    }
};
} // namespace
std::unique_ptr<ICalibrationEngine> makeCalibrationEngine() {
    return std::make_unique<CalibrationEngine>();
}
} // namespace camcalib
