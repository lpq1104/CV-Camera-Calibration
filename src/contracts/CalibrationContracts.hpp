// Define shared calibration data types, errors and the synchronous engine interface.

#pragma once

#include <opencv2/core.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace camcalib
{
// Shared algorithm/application/UI contracts; the core depends only on C++ and OpenCV.
inline constexpr int kContractVersion = 1;
using ImageId = std::string;
using Revision = std::uint64_t;
using TaskId = std::uint64_t;
enum class PatternType
{
    Checkerboard,
    AsymmetricCircles,
    SymmetricCircles
};
enum class LensModel
{
    Pinhole,
    Fisheye
};
enum class LengthUnit
{
    Millimeter,
    Centimeter,
    Meter
};
enum class ErrorCode
{
    InvalidConfig,
    InvalidImage,
    ImageReadFailed,
    CornersNotFound,
    InsufficientViews,
    ImageSizeMismatch,
    InvalidPoints,
    DuplicateImageId,
    CalibrationFailed,
    InvalidResult,
    Busy,
    Cancelled,
    StaleResult,
    IoFailed,
    UnsupportedVersion,
    MissingFile,
    InputChanged
};
struct OperationError
{
    ErrorCode code;
    std::string message;
    std::optional<ImageId> imageId;
    std::string detail;
};
// Success holds T and failure holds OperationError; inspect the variant before reading.
template <class T> using Outcome = std::variant<T, OperationError>;
struct Success
{
};
struct SolverOptions
{
    int radialCoefficients = 3;
    bool tangentialDistortion = true;
    int maxIterations = 100;
    double epsilon = 1e-6;
    // Pinhole supports two/three radial terms and optional tangential distortion.
    // Fisheye always fits four radial terms with zero skew and condition checks.
};
struct CalibrationConfig
{
    PatternType pattern = PatternType::Checkerboard;
    LensModel model = LensModel::Pinhole;
    int innerCols = 9;
    int innerRows = 6;
    double squareSize =
        25.0; // Default 25 mm; zero permits detection but blocks physical calibration.
    LengthUnit unit = LengthUnit::Millimeter;
    SolverOptions solver;
    bool highDistortion = false; // Detector strategy; independent of lens model.
};
enum class DetectionState
{
    NotRun,
    Success,
    Failed
};
struct ImageRecord
{
    ImageId imageId;
    std::string pathUtf8;
    cv::Size imageSize;
    bool selected = true;
    DetectionState detectionState = DetectionState::NotRun;
};
struct DetectionResult
{
    ImageId imageId;
    cv::Size imageSize;
    std::vector<cv::Point2f>
        corners; // Complete grid in original image pixels, preserving detector row-major order.
};
struct CalibrationView
{
    ImageId imageId;
    cv::Size imageSize;
    std::vector<cv::Point2f> observed;
};
struct ViewProjection
{
    // Board-to-camera pose: X_camera = R * X_board + t; axis-angle in rad, t in mm.
    ImageId imageId;
    cv::Vec3d rvec;
    cv::Vec3d tvecMm;
    std::vector<cv::Point2f> observed;
    std::vector<cv::Point2f> projected;
};
struct CalibrationSolution
{
    std::string resultId; // Assigned by the application after successful fitting.
    Revision inputRevision =
        0; // Input snapshot revision; prevents stale results from replacing newer work.
    CalibrationConfig config;
    cv::Size imageSize;
    cv::Matx33d K = cv::Matx33d::eye();
    std::vector<double> D; // Pinhole: k1,k2,p1,p2,k3. Fisheye: k1,k2,k3,k4. Never interchange them.
    std::vector<ViewProjection> views;
    double openCvRmsPx = 0.0;
};
struct ViewError
{
    ImageId imageId;
    std::uint64_t pointCount = 0;
    double rmsPx = 0.0;
};
struct ErrorSummary
{
    double overallRmsPx = 0.0;
    std::vector<ViewError> perView;
};
struct CalibrationResult
{
    CalibrationSolution solution;
    ErrorSummary errors; // Independently computed from point pairs; retained alongside OpenCV RMS.
};
struct UndistortOptions
{
    double fieldOfView = 0.0;  // [0,1]: pinhole alpha / fisheye balance (model-specific controls).
    double fisheyeScale = 1.0; // Positive fisheye focal scale: >1 zooms in, <1 widens the view.
};
struct UndistortResult
{
    cv::Mat
        image; // Same size/type as input, with an independent buffer; black borders are allowed.
    cv::Matx33d newK;
};
struct TaskContext
{
    TaskId taskId = 0;
    Revision inputRevision = 0;
};
enum class Stage
{
    Detect,
    Calibrate,
    Undistort
};
struct ProgressInfo
{
    TaskContext context;
    Stage stage = Stage::Detect;
    std::uint64_t completed = 0;
    std::uint64_t total =
        0; // Zero means unknown total; display an indeterminate progress indicator.
    std::optional<ImageId> imageId;
    bool cancellable = false;
};
enum class AppState
{
    Empty,
    NeedsDetection,
    Detecting,
    ReadyToCalibrate,
    Calibrating,
    ResultValid,
    Failed
};

// Synchronous, input-preserving algorithms. The controller owns I/O and worker scheduling.
// Pixel coordinates refer to original images: origin top-left, x right, y down.
class ICalibrationEngine
{
  public:
    virtual ~ICalibrationEngine() = default;
    virtual Outcome<DetectionResult> detect(const ImageId &, const cv::Mat &,
                                            const CalibrationConfig &) const = 0;
    virtual Outcome<CalibrationSolution> calibrate(const std::vector<CalibrationView> &,
                                                   const CalibrationConfig &) const = 0;
    virtual Outcome<UndistortResult> undistort(const cv::Mat &, const CalibrationSolution &,
                                               const UndistortOptions &) const = 0;
};
// Create the production engine; tests may inject another implementation of the interface.
std::unique_ptr<ICalibrationEngine> makeCalibrationEngine();
} // namespace camcalib
