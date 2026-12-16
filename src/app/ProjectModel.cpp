#include "ProjectModel.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace camcalib {
namespace {
OperationError error(ErrorCode code, const char* text) { return {code, text, {}, {}}; }
bool sameConfig(const CalibrationConfig& a, const CalibrationConfig& b) {
    return a.model == b.model && a.innerCols == b.innerCols && a.innerRows == b.innerRows &&
        a.squareSize == b.squareSize && a.unit == b.unit &&
        a.solver.maxIterations == b.solver.maxIterations && a.solver.epsilon == b.solver.epsilon;
}
bool validConfig(const CalibrationConfig& c) {
    return (c.model == LensModel::Pinhole || c.model == LensModel::Fisheye) &&
        (c.unit == LengthUnit::Millimeter || c.unit == LengthUnit::Centimeter || c.unit == LengthUnit::Meter) &&
        c.innerCols >= 3 && c.innerRows >= 3 &&
        static_cast<long long>(c.innerCols) * c.innerRows <= std::numeric_limits<int>::max() &&
        std::isfinite(c.squareSize) && c.squareSize >= 0 &&
        c.solver.maxIterations > 0 && std::isfinite(c.solver.epsilon) && c.solver.epsilon > 0;
}
bool finitePoint(cv::Point2f p) { return std::isfinite(p.x) && std::isfinite(p.y); }
}
SnapshotPtr ProjectModel::snapshot() const { return std::make_shared<const ProjectSnapshot>(state_); }
const ImageRecord* ProjectModel::image(const ImageId& id) const {
    for (const auto& row : state_.images) if (row.record.imageId == id) return &row.record;
    return nullptr;
}
DetectionPtr ProjectModel::detection(const ImageId& id) const {
    const auto it = detections_.find(id);
    return it == detections_.end() ? DetectionPtr{} : std::make_shared<const DetectionResult>(it->second);
}
void ProjectModel::refresh() {
    std::size_t selected = 0, successful = 0;
    cv::Size common;
    bool uniform = true;
    for (const auto& row : state_.images) if (row.record.selected) {
        ++selected;
        if (row.record.detectionState == DetectionState::Success) {
            ++successful;
            if (common.empty()) common = row.record.imageSize;
            else if (common != row.record.imageSize) uniform = false;
        }
    }
    state_.busy = task_.has_value();
    state_.canDetect = !state_.busy && selected > 0;
    state_.canCalibrate = !state_.busy && successful >= 3 && uniform && state_.config.squareSize > 0;
    state_.canExport = !state_.busy && result_ && result_->solution.inputRevision == state_.inputRevision;
    state_.canCancel = state_.busy && stage_ == Stage::Detect;
    state_.canSave = !state_.busy && !state_.images.empty();
    if (state_.busy) {
        state_.state = stage_ == Stage::Detect ? AppState::Detecting : AppState::Calibrating;
    } else if (state_.images.empty()) state_.state = AppState::Empty;
    else if (state_.canExport) state_.state = AppState::ResultValid;
    else if (state_.canCalibrate) state_.state = AppState::ReadyToCalibrate;
    else state_.state = AppState::NeedsDetection;
}
void ProjectModel::changed(bool clearDetections) {
    ++state_.inputRevision;
    state_.dirty = true;
    result_.reset();
    for (auto& row : state_.images) {
        row.rmsPx.reset();
        if (clearDetections) {
            row.record.detectionState = DetectionState::NotRun;
            row.detectionError.reset();
        }
    }
    if (clearDetections) detections_.clear();
    refresh();
}
Outcome<Success> ProjectModel::addImages(const std::vector<ImageRecord>& images) {
    if (task_) return error(ErrorCode::Busy, "任务运行期间不能导入图片");
    std::unordered_set<ImageId> ids;
    for (const auto& row : state_.images) ids.insert(row.record.imageId);
    for (const auto& record : images) {
        if (record.imageId.empty() || !ids.insert(record.imageId).second)
            return error(ErrorCode::DuplicateImageId, "图片 ID 为空或重复");
        if (record.pathUtf8.empty() || record.imageSize.width <= 0 || record.imageSize.height <= 0)
            return error(ErrorCode::InvalidImage, "图片路径或尺寸无效");
    }
    if (images.empty()) return Success{};
    for (auto record : images) {
        record.detectionState = DetectionState::NotRun;
        state_.images.push_back({std::move(record), {}, {}});
    }
    changed(false);
    return Success{};
}
Outcome<Success> ProjectModel::removeImage(const ImageId& id) {
    if (task_) return error(ErrorCode::Busy, "任务运行期间不能移除图片");
    if (!image(id)) return error(ErrorCode::InvalidImage, "找不到该图片");
    auto& rows = state_.images;
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const ImageRow& r) { return r.record.imageId == id; }), rows.end());
    detections_.erase(id);
    if (state_.previewImageId == id) state_.previewImageId.reset();
    changed(false);
    return Success{};
}
Outcome<Success> ProjectModel::setSelected(const ImageId& id, bool selected) {
    if (task_) return error(ErrorCode::Busy, "任务运行期间不能修改参与选择");
    for (auto& row : state_.images) if (row.record.imageId == id) {
        if (row.record.selected != selected) { row.record.selected = selected; changed(false); }
        return Success{};
    }
    return error(ErrorCode::InvalidImage, "找不到该图片");
}
Outcome<Success> ProjectModel::setConfig(const CalibrationConfig& config) {
    if (task_) return error(ErrorCode::Busy, "任务运行期间不能修改配置");
    if (!validConfig(config)) return error(ErrorCode::InvalidConfig, "检查镜头、内角点行列、边长、单位和求解选项");
    if (!sameConfig(config, state_.config)) { state_.config = config; changed(true); }
    return Success{};
}
Outcome<Success> ProjectModel::setPreview(const ImageId& id) {
    if (task_) return error(ErrorCode::Busy, "任务运行期间暂不切换预览");
    if (!image(id)) return error(ErrorCode::InvalidImage, "找不到该图片");
    state_.previewImageId = id;
    return Success{}; // Display selection is not a persistent input mutation.
}
bool ProjectModel::isCurrent(TaskContext c) const {
    return task_ && task_->taskId == c.taskId && task_->inputRevision == c.inputRevision && c.inputRevision == state_.inputRevision;
}
Outcome<TaskContext> ProjectModel::beginTask(Stage stage) {
    if (task_) return error(ErrorCode::Busy, "已有任务正在运行");
    if (stage != Stage::Detect && stage != Stage::Calibrate)
        return error(ErrorCode::InvalidConfig, "该入口只管理检测和标定任务");
    if (stage == Stage::Detect && !state_.canDetect) return error(ErrorCode::InvalidImage, "请先选择图片");
    if (stage == Stage::Calibrate && !state_.canCalibrate)
        return error(ErrorCode::InsufficientViews, "需要合法边长和至少三张同尺寸、选中且检测成功的图片");
    task_ = TaskContext{++nextTask_, state_.inputRevision};
    stage_ = stage;
    result_.reset();
    for (auto& row : state_.images) {
        row.rmsPx.reset();
        if (stage == Stage::Detect && row.record.selected) {
            row.record.detectionState = DetectionState::NotRun;
            row.detectionError.reset();
            detections_.erase(row.record.imageId);
        }
    }
    refresh();
    return *task_;
}
Outcome<Success> ProjectModel::applyDetection(TaskContext c, const ImageId& id, Outcome<DetectionResult> value) {
    if (!isCurrent(c) || stage_ != Stage::Detect) return error(ErrorCode::StaleResult, "忽略过期检测结果");
    auto row = std::find_if(state_.images.begin(), state_.images.end(), [&](const ImageRow& r) { return r.record.imageId == id; });
    if (row == state_.images.end() || !row->record.selected) return error(ErrorCode::InvalidImage, "图片不在当前检测输入中");
    if (auto* failure = std::get_if<OperationError>(&value)) {
        failure->imageId = id;
        row->detectionError = *failure;
        row->record.detectionState = DetectionState::Failed;
        detections_.erase(id);
    } else {
        auto detected = std::get<DetectionResult>(std::move(value));
        if (detected.imageId != id || detected.imageSize != row->record.imageSize ||
            detected.corners.size() != static_cast<std::size_t>(state_.config.innerCols) * state_.config.innerRows ||
            !std::all_of(detected.corners.begin(), detected.corners.end(), [&](cv::Point2f p) {
                return finitePoint(p) && p.x >= 0 && p.y >= 0 && p.x < detected.imageSize.width && p.y < detected.imageSize.height;
            })) return error(ErrorCode::InvalidPoints, "检测点集与当前图片不匹配");
        detections_[id] = std::move(detected);
        row->detectionError.reset();
        row->record.detectionState = DetectionState::Success;
    }
    state_.dirty = true;
    refresh();
    return Success{};
}
Outcome<Success> ProjectModel::finishTask(TaskContext c, std::optional<OperationError> failure) {
    if (!isCurrent(c)) return error(ErrorCode::StaleResult, "忽略过期任务回调");
    task_.reset();
    refresh();
    if (failure && failure->code != ErrorCode::Cancelled) state_.state = AppState::Failed;
    return Success{};
}
Outcome<Success> ProjectModel::acceptResult(TaskContext c, const CalibrationResult& result) {
    if (!isCurrent(c) || stage_ != Stage::Calibrate || result.solution.inputRevision != c.inputRevision)
        return error(ErrorCode::StaleResult, "忽略过期标定结果");
    const auto& s = result.solution;
    if (s.resultId.empty() || !sameConfig(s.config, state_.config) ||
        s.D.size() != (s.config.model == LensModel::Pinhole ? 5u : 4u) ||
        s.K(0,0) <= 0 || s.K(1,1) <= 0 || s.K(0,1) != 0 || s.K(1,0) != 0 ||
        s.K(2,0) != 0 || s.K(2,1) != 0 || s.K(2,2) != 1 ||
        !std::all_of(std::begin(s.K.val), std::end(s.K.val), [](double x) { return std::isfinite(x); }) ||
        !std::all_of(s.D.begin(), s.D.end(), [](double x) { return std::isfinite(x); }) ||
        !std::isfinite(s.openCvRmsPx) || s.openCvRmsPx < 0 ||
        !std::isfinite(result.errors.overallRmsPx) || result.errors.overallRmsPx < 0)
        return error(ErrorCode::InvalidResult, "标定参数无效或与当前配置不匹配");
    std::unordered_set<ImageId> expected;
    for (const auto& row : state_.images) if (row.record.selected && row.record.detectionState == DetectionState::Success) {
        if (row.record.imageSize != s.imageSize) return error(ErrorCode::ImageSizeMismatch, "标定结果尺寸不匹配");
        expected.insert(row.record.imageId);
    }
    if (s.views.size() != expected.size() || result.errors.perView.size() != expected.size())
        return error(ErrorCode::InvalidResult, "标定结果没有覆盖全部有效输入");
    auto viewIds = expected;
    for (const auto& view : s.views) {
        const auto detected = detections_.find(view.imageId);
        if (!viewIds.erase(view.imageId) || detected == detections_.end() || view.observed != detected->second.corners ||
            view.projected.size() != view.observed.size() ||
            !std::all_of(view.projected.begin(), view.projected.end(), finitePoint))
            return error(ErrorCode::InvalidResult, "结果图片 ID 或点集不匹配");
        for (int j = 0; j < 3; ++j) if (!std::isfinite(view.rvec[j]) || !std::isfinite(view.tvecMm[j]))
            return error(ErrorCode::InvalidResult, "外参含非有限数值");
    }
    for (const auto& value : result.errors.perView) {
        if (!expected.erase(value.imageId) || value.pointCount != detections_.at(value.imageId).corners.size() ||
            !std::isfinite(value.rmsPx) || value.rmsPx < 0)
            return error(ErrorCode::InvalidResult, "逐图误差与输入不匹配");
    }
    result_ = std::make_shared<const CalibrationResult>(result);
    for (auto& row : state_.images) for (const auto& value : result.errors.perView)
        if (value.imageId == row.record.imageId) row.rmsPx = value.rmsPx;
    state_.dirty = true;
    task_.reset();
    refresh();
    return Success{};
}
} // namespace camcalib
