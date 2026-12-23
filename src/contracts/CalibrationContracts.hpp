#pragma once

#include <opencv2/core.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace camcalib {
// A/B/C 共用的数据契约：核心层只依赖 C++ 和 OpenCV，不依赖 Qt。
inline constexpr int kContractVersion = 1;
using ImageId = std::string;
using Revision = std::uint64_t;
using TaskId = std::uint64_t;
enum class PatternType { Checkerboard, AsymmetricCircles, SymmetricCircles };
enum class LensModel { Pinhole, Fisheye };
enum class LengthUnit { Millimeter, Centimeter, Meter };
enum class ErrorCode {
    InvalidConfig, InvalidImage, ImageReadFailed, CornersNotFound,
    InsufficientViews, ImageSizeMismatch, InvalidPoints, DuplicateImageId,
    CalibrationFailed, InvalidResult, Busy, Cancelled, StaleResult,
    IoFailed, UnsupportedVersion, MissingFile, InputChanged
};
struct OperationError {
    ErrorCode code;
    std::string message;
    std::optional<ImageId> imageId;
    std::string detail;
};
// 成功持有 T，失败持有 OperationError；调用方先判断分支，不能用空结果表示成功。
template<class T> using Outcome = std::variant<T, OperationError>;
struct Success {};
struct SolverOptions {
    int radialCoefficients = 3;
    bool tangentialDistortion = true;
    int maxIterations = 100;
    double epsilon = 1e-6;
    // v1 固定普通模型 flags=0；鱼眼使用重新估计外参、检查条件数、固定 skew。
};
struct CalibrationConfig {
    PatternType pattern = PatternType::Checkerboard;
    LensModel model = LensModel::Pinhole;
    int innerCols = 9;
    int innerRows = 6;
    double squareSize = 25.0; // 默认 25 mm；0 仍表示尚未确认，检测可用、标定不可用。
    LengthUnit unit = LengthUnit::Millimeter;
    SolverOptions solver;
    bool highDistortion = false; // Detector strategy; independent of lens model.
};
enum class DetectionState { NotRun, Success, Failed };
struct ImageRecord {
    ImageId imageId;
    std::string pathUtf8;
    cv::Size imageSize;
    bool selected = true;
    DetectionState detectionState = DetectionState::NotRun;
};
struct DetectionResult {
    ImageId imageId;
    cv::Size imageSize;
    std::vector<cv::Point2f> corners; // 完整棋盘格的原图像素坐标，保留检测器的逐行顺序。
};
struct CalibrationView {
    ImageId imageId;
    cv::Size imageSize;
    std::vector<cv::Point2f> observed;
};
struct ViewProjection {
    // 外参表示“标定板到相机”的变换；rvec 为轴角向量（rad），tvecMm 为毫米。
    ImageId imageId;
    cv::Vec3d rvec;
    cv::Vec3d tvecMm;
    std::vector<cv::Point2f> observed;
    std::vector<cv::Point2f> projected;
};
struct CalibrationSolution {
    std::string resultId; // 求解成功后由 C 分配结果 ID。
    Revision inputRevision = 0; // 由 C 填入任务输入快照的版本，防止旧结果覆盖新输入。
    CalibrationConfig config;
    cv::Size imageSize;
    cv::Matx33d K = cv::Matx33d::eye();
    std::vector<double> D; // 普通：k1,k2,p1,p2,k3；鱼眼：k1,k2,k3,k4，不可混用。
    std::vector<ViewProjection> views;
    double openCvRmsPx = 0.0;
};
struct ViewError {
    ImageId imageId;
    std::uint64_t pointCount = 0;
    double rmsPx = 0.0;
};
struct ErrorSummary {
    double overallRmsPx = 0.0;
    std::vector<ViewError> perView;
};
struct CalibrationResult {
    CalibrationSolution solution;
    ErrorSummary errors; // 由 C 根据观测/重投影点独立计算，与 OpenCV 返回的 RMS 分别保留。
};
struct UndistortOptions {
    double fieldOfView = 0.0; // [0,1]：普通模型的 alpha / 鱼眼模型的 balance。
    double fisheyeScale = 1.0; // 正数：鱼眼输出焦距的倍率，>1 放大，<1 扩大视野。
};
struct UndistortResult {
    cv::Mat image; // 与输入尺寸/类型相同，输出持有自己的图像缓冲，允许出现黑边。
    cv::Matx33d newK;
};
struct TaskContext {
    TaskId taskId = 0;
    Revision inputRevision = 0;
};
enum class Stage { Detect, Calibrate, Undistort };
struct ProgressInfo {
    TaskContext context;
    Stage stage = Stage::Detect;
    std::uint64_t completed = 0;
    std::uint64_t total = 0; // 0 表示总量未知，界面应显示忙碌状态。
    std::optional<ImageId> imageId;
    bool cancellable = false;
};
enum class AppState { Empty, NeedsDetection, Detecting, ReadyToCalibrate,
                      Calibrating, ResultValid, Failed };

// A 实现同步算法；C 负责读图、后台调度和取消，B 通过 C 获取显示数据。
class ICalibrationEngine {
public:
    virtual ~ICalibrationEngine() = default;
    virtual Outcome<DetectionResult> detect(
        const ImageId&, const cv::Mat&, const CalibrationConfig&) const = 0;
    virtual Outcome<CalibrationSolution> calibrate(
        const std::vector<CalibrationView>&, const CalibrationConfig&) const = 0;
    virtual Outcome<UndistortResult> undistort(
        const cv::Mat&, const CalibrationSolution&, const UndistortOptions&) const = 0;
};
// A 提供真实引擎工厂；C 可注入同一接口的模拟实现，独立开发应用逻辑。
std::unique_ptr<ICalibrationEngine> makeCalibrationEngine();
} // namespace camcalib
