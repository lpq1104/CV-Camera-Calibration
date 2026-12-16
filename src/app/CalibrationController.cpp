#include "CalibrationController.hpp"
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <opencv2/imgcodecs.hpp>
#include <cmath>

namespace camcalib {
CalibrationController::CalibrationController(QObject* parent) : ControllerContract(parent) {
    qRegisterMetaType<TaskContext>(); qRegisterMetaType<ProgressInfo>();
    qRegisterMetaType<OperationError>(); qRegisterMetaType<SnapshotPtr>();
    qRegisterMetaType<ResultPtr>(); qRegisterMetaType<DetectionPtr>(); qRegisterMetaType<ImagePtr>();
}
SnapshotPtr CalibrationController::snapshot() const {
    auto state = std::make_shared<ProjectSnapshot>(*model_.snapshot());
    // Model readiness is implemented; execution/storage capabilities are enabled when those modules arrive.
    state->canDetect = state->canCalibrate = state->canCancel = state->canSave = state->canExport = false;
    return state;
}
TaskContext CalibrationController::context() { return {++requestId_, model_.snapshot()->inputRevision}; }
void CalibrationController::publish(Outcome<Success> answer) {
    if (const auto* failure = std::get_if<OperationError>(&answer)) emit operationFailed(context(), *failure);
    else emit stateChanged(snapshot());
}
Outcome<cv::Mat> CalibrationController::readImage(const QString& path, const ImageId& id) const {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return OperationError{ErrorCode::ImageReadFailed, "无法读取图片文件", id.empty() ? std::nullopt : std::optional<ImageId>(id), file.errorString().toStdString()};
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError || bytes.isEmpty())
        return OperationError{ErrorCode::ImageReadFailed, "图片为空或读取失败", {}, file.errorString().toStdString()};
    try {
        const std::vector<uchar> buffer(bytes.begin(), bytes.end());
        auto image = cv::imdecode(buffer, cv::IMREAD_COLOR);
        if (!image.empty()) return image;
    } catch (const cv::Exception& e) {
        return OperationError{ErrorCode::ImageReadFailed, "图片解码失败", {}, e.what()};
    }
    return OperationError{ErrorCode::ImageReadFailed, "文件不是可读取的图片", {}, path.toUtf8().toStdString()};
}
void CalibrationController::requestImport(const QStringList& paths) {
    if (model_.snapshot()->busy) { publish(OperationError{ErrorCode::Busy, "任务运行期间不能导入", {}, {}}); return; }
    if (paths.empty()) return;
    std::vector<ImageRecord> records;
    QStringList known;
    const auto before = model_.snapshot();
    for (const auto& row : before->images)
        known.push_back(QFileInfo(QString::fromUtf8(row.record.pathUtf8.c_str())).canonicalFilePath());
    const auto request = context();
    std::vector<OperationError> failures;
    for (const auto& path : paths) {
        const auto canonical = QFileInfo(path).canonicalFilePath();
        if (!canonical.isEmpty() && known.contains(canonical, Qt::CaseSensitive)) continue;
        auto image = readImage(path);
        if (const auto* failure = std::get_if<OperationError>(&image)) { failures.push_back(*failure); continue; }
        const auto absolute = QFileInfo(path).absoluteFilePath();
        records.push_back({QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString(),
            absolute.toUtf8().toStdString(), std::get<cv::Mat>(image).size(), true, DetectionState::NotRun});
        known.push_back(canonical);
    }
    if (!records.empty()) publish(model_.addImages(records));
    for (const auto& failure : failures) emit operationFailed({request.taskId, model_.snapshot()->inputRevision}, failure);
    emit operationFinished({request.taskId, model_.snapshot()->inputRevision});
}
void CalibrationController::requestRemove(const ImageId& id) { publish(model_.removeImage(id)); }
void CalibrationController::requestSetSelected(const ImageId& id, bool value) { publish(model_.setSelected(id, value)); }
void CalibrationController::requestSetConfig(const CalibrationConfig& value) { publish(model_.setConfig(value)); }
void CalibrationController::requestPreview(const ImageId& id) {
    auto answer = model_.setPreview(id);
    if (std::holds_alternative<OperationError>(answer)) { publish(answer); return; }
    const auto request = context();
    const auto path = QString::fromUtf8(model_.image(id)->pathUtf8.c_str());
    auto image = readImage(path, id);
    if (const auto* failure = std::get_if<OperationError>(&image)) { emit operationFailed(request, *failure); return; }
    if (std::get<cv::Mat>(image).size() != model_.image(id)->imageSize) {
        emit operationFailed(request, {ErrorCode::InputChanged, "图片尺寸已变化，请移除后重新导入", id, {}});
        return;
    }
    emit stateChanged(snapshot());
    emit previewReady(request, id, std::make_shared<const cv::Mat>(std::get<cv::Mat>(image).clone()));
    if (auto detected = model_.detection(id)) emit detectionReady(request, detected);
    emit operationFinished(request);
}
void CalibrationController::unavailable(const char* message) {
    emit operationFailed(context(), {ErrorCode::InvalidConfig, message, {}, {}});
}
void CalibrationController::requestDetect() {
    if (!model_.snapshot()->canDetect) { unavailable("请先导入并选择图片"); return; }
    unavailable("后台检测尚未接入，下一阶段完成");
}
void CalibrationController::requestCalibrate() {
    if (!model_.snapshot()->canCalibrate) { unavailable("需要合法边长和至少三张同尺寸、检测成功的图片"); return; }
    unavailable("后台标定尚未接入，下一阶段完成");
}
void CalibrationController::requestUndistort(const ImageId&, const UndistortOptions&) {
    if (!model_.snapshot()->canExport) { emit operationFailed(context(), {ErrorCode::StaleResult, "没有当前有效标定结果", {}, {}}); return; }
    unavailable("后台去畸变尚未接入");
}
void CalibrationController::requestCancel() { unavailable("当前没有可取消的后台任务"); }
void CalibrationController::requestSaveProject(const QString&) { unavailable("项目保存将在存储阶段实现"); }
void CalibrationController::requestLoadProject(const QString&) { unavailable("项目恢复将在存储阶段实现"); }
void CalibrationController::requestExport(const QString&, ExportKind) {
    if (!model_.snapshot()->canExport) { emit operationFailed(context(), {ErrorCode::StaleResult, "没有当前有效标定结果，不能导出", {}, {}}); return; }
    unavailable("参数与 CSV 导出将在存储阶段实现");
}
} // namespace camcalib
