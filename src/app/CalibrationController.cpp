// Coordinate project requests, background calibration tasks and UI notifications.

#include "CalibrationController.hpp"
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <opencv2/imgcodecs.hpp>
#include <cmath>
#include "ErrorEvaluator.hpp"
#include "CalibrationSerializer.hpp"
#include "ProjectRepository.hpp"
#include <QCryptographicHash>
#include <QMetaObject>
#include <stdexcept>

namespace camcalib {
CalibrationController::CalibrationController(QObject* parent)
    : CalibrationController(std::shared_ptr<const ICalibrationEngine>(makeCalibrationEngine()), parent) {}
CalibrationController::CalibrationController(std::shared_ptr<const ICalibrationEngine> engine, QObject* parent)
    : ControllerContract(parent), engine_(std::move(engine)) {
    if (!engine_) throw std::invalid_argument("Calibration engine must not be null");
    qRegisterMetaType<TaskContext>(); qRegisterMetaType<ProgressInfo>();
    qRegisterMetaType<OperationError>(); qRegisterMetaType<SnapshotPtr>();
    qRegisterMetaType<ResultPtr>(); qRegisterMetaType<DetectionPtr>(); qRegisterMetaType<ImagePtr>();
}
CalibrationController::~CalibrationController() {
    if (cancelled_) cancelled_->store(true);
    if (worker_) { worker_->wait(); delete worker_; }
}
SnapshotPtr CalibrationController::snapshot() const {
    auto state = std::make_shared<ProjectSnapshot>(*model_.snapshot());
    // Model owns readiness; the controller adds the current project file location.
    state->projectPathUtf8=projectPath_.toUtf8().toStdString();
    return state;
}
TaskContext CalibrationController::context() { return {++requestId_, model_.snapshot()->inputRevision}; }
void CalibrationController::publish(Outcome<Success> answer) {
    if (const auto* failure = std::get_if<OperationError>(&answer)) emit operationFailed(context(), *failure);
    else emit stateChanged(snapshot());
}
Outcome<cv::Mat> CalibrationController::readImage(const QString& path, const ImageId& id, QString* hash) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return OperationError{ErrorCode::ImageReadFailed, "无法读取图片文件", id.empty() ? std::nullopt : std::optional<ImageId>(id), file.errorString().toStdString()};
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError || bytes.isEmpty())
        return OperationError{ErrorCode::ImageReadFailed, "图片为空或读取失败", {}, file.errorString().toStdString()};
    try {
        const std::vector<uchar> buffer(bytes.begin(), bytes.end());
        auto image = cv::imdecode(buffer, cv::IMREAD_COLOR);
        if (!image.empty()) {
            if(hash)*hash=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
            return image;
        }
    } catch (const cv::Exception& e) {
        return OperationError{ErrorCode::ImageReadFailed, "图片解码失败", {}, e.what()};
    }
    return OperationError{ErrorCode::ImageReadFailed, "文件不是可读取的图片", {}, path.toUtf8().toStdString()};
}
void CalibrationController::requestNewProject() {
    if (worker_ || model_.snapshot()->busy) return;
    ProjectState empty;
    auto restored = model_.restore(empty);
    if (auto* error = std::get_if<OperationError>(&restored)) { emit operationFailed(context(),*error); return; }
    projectPath_.clear(); sourceHashes_.clear();
    emit stateChanged(snapshot());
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
        QString hash;auto image = readImage(path,{},&hash);
        if (const auto* failure = std::get_if<OperationError>(&image)) {
            auto detail = *failure;
            detail.detail = path.toUtf8().toStdString() + "\n" + detail.detail;
            failures.push_back(std::move(detail)); continue;
        }
        const auto absolute = QFileInfo(path).absoluteFilePath();
        records.push_back({QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString(),
            absolute.toUtf8().toStdString(), std::get<cv::Mat>(image).size(), true, DetectionState::NotRun});
        sourceHashes_[records.back().imageId]=hash;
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
void CalibrationController::requestDetect() { startTask(Stage::Detect); }
void CalibrationController::requestCalibrate() { startTask(Stage::Calibrate); }
void CalibrationController::startTask(Stage stage) {
    if (worker_) { emit operationFailed(context(), {ErrorCode::Busy, "已有后台任务正在运行", {}, {}}); return; }
    auto answer = model_.beginTask(stage);
    if (auto* failure = std::get_if<OperationError>(&answer)) { emit operationFailed(context(), *failure); return; }
    const auto task = std::get<TaskContext>(answer);
    const auto input = model_.snapshot();
    std::vector<CalibrationView> views;
    for (const auto& row : input->images) if (row.record.selected)
        if (auto detection = model_.detection(row.record.imageId))
            views.push_back({detection->imageId, detection->imageSize, detection->corners});
    active_ = task; activeStage_ = stage;
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    worker_ = QThread::create([this, task, input, stage, views, engine = engine_, cancel = cancelled_] {
        // Only immutable inputs and the engine are accessed here. All model/UI writes are queued.
        auto post = [this](auto callback) { QMetaObject::invokeMethod(this, std::move(callback), Qt::QueuedConnection); };
        auto progress = [&](std::uint64_t completed, std::uint64_t total, std::optional<ImageId> id = {}) {
            post([this, info = ProgressInfo{task, stage, completed, total, id, stage == Stage::Detect}] {
                if (model_.isCurrent(info.context)) emit progressChanged(info);
            });
        };
        std::optional<OperationError> failure;
        std::optional<CalibrationResult> result;
        try {
            if (stage == Stage::Detect) {
                std::uint64_t total = 0, done = 0;
                for (const auto& row : input->images) if (row.record.selected) ++total;
                progress(0, total);
                for (const auto& row : input->images) if (row.record.selected) {
                    if (cancel->load()) break;
                    const auto record = row.record;
                    QString hash;auto image = readImage(QString::fromUtf8(record.pathUtf8.c_str()), record.imageId,&hash);
                    Outcome<DetectionResult> detected;
                    if (auto* error = std::get_if<OperationError>(&image)) detected = *error;
                    else if (std::get<cv::Mat>(image).size() != record.imageSize)
                        detected = OperationError{ErrorCode::InputChanged, "图片尺寸已变化，请重新导入", record.imageId, {}};
                    else detected = engine->detect(record.imageId, std::get<cv::Mat>(image), input->config);
                    post([this, task, id = record.imageId, hash, detected = std::move(detected)]() mutable {
                        if (!model_.isCurrent(task)) return;
                        if(!hash.isEmpty())sourceHashes_[id]=hash;
                        auto applied = model_.applyDetection(task, id, std::move(detected));
                        if (auto* error = std::get_if<OperationError>(&applied))
                            model_.applyDetection(task, id, *error);
                        emit stateChanged(snapshot());
                        if (auto value = model_.detection(id)) emit detectionReady(task, value);
                        else {
                            const auto state = model_.snapshot();
                            for (const auto& row : state->images)
                                if (row.record.imageId == id && row.detectionError) emit operationFailed(task, *row.detectionError);
                        }
                    });
                    progress(++done, total, record.imageId);
                }
                if (cancel->load()) failure = OperationError{ErrorCode::Cancelled, "检测已取消，保留已完成结果", {}, {}};
            } else {
                progress(0, 1);
                auto solved = engine->calibrate(views, input->config);
                if (auto* error = std::get_if<OperationError>(&solved)) failure = *error;
                else {
                    auto solution = std::get<CalibrationSolution>(std::move(solved));
                    solution.inputRevision = task.inputRevision;
                    solution.resultId = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
                    auto errors = evaluateErrors(solution.views);
                    if (auto* error = std::get_if<OperationError>(&errors)) failure = *error;
                    else result = CalibrationResult{std::move(solution), std::get<ErrorSummary>(std::move(errors))};
                }
                progress(1, 1);
            }
        } catch (const std::exception& e) {
            failure = OperationError{ErrorCode::CalibrationFailed, "后台任务失败", {}, e.what()};
        } catch (...) {
            failure = OperationError{ErrorCode::CalibrationFailed, "后台任务发生未知异常", {}, {}};
        }
        post([this, task, failure, result = std::move(result)]() mutable { finish(task, failure, std::move(result)); });
    });
    worker_->start();
    emit stateChanged(snapshot());
}
void CalibrationController::finish(TaskContext task, std::optional<OperationError> failure,
                                    std::optional<CalibrationResult> result) {
    if (!active_ || active_->taskId != task.taskId || active_->inputRevision != task.inputRevision) return;
    worker_->wait(); delete worker_; worker_ = nullptr;
    cancelled_.reset(); active_.reset();
    if (!model_.isCurrent(task)) return;
    if (result && !failure) {
        auto accepted = model_.acceptResult(task, *result);
        if (auto* error = std::get_if<OperationError>(&accepted)) failure = *error;
    }
    if (!result || failure) model_.finishTask(task, failure);
    const auto acceptedResult = !failure && result ? model_.result() : ResultPtr{};
    emit stateChanged(snapshot());
    if (acceptedResult) emit resultReady(task, acceptedResult);
    if (failure) emit operationFailed(task, *failure);
    emit operationFinished(task);
}
void CalibrationController::requestUndistort(const ImageId& id, const UndistortOptions& options) {
    if (!std::isfinite(options.fisheyeScale) || options.fisheyeScale <= 0) {
        emit operationFailed(context(), {ErrorCode::InvalidConfig, "鱼眼缩放倍率必须为有限正数", id, {}}); return;
    }
    if (worker_) { emit operationFailed(context(), {ErrorCode::Busy, "已有后台任务正在运行", id, {}}); return; }
    const auto* imageRecord = model_.image(id);
    if (!imageRecord) { emit operationFailed(context(), {ErrorCode::InvalidImage, "找不到该图片", id, {}}); return; }
    if (!std::isfinite(options.fieldOfView) || options.fieldOfView < 0 || options.fieldOfView > 1) {
        emit operationFailed(context(), {ErrorCode::InvalidConfig, "视野参数必须在 0 到 1 之间", id, {}}); return;
    }
    auto answer = model_.beginTask(Stage::Undistort);
    if (auto* error = std::get_if<OperationError>(&answer)) { emit operationFailed(context(), *error); return; }
    const auto task = std::get<TaskContext>(answer);
    const auto record = *imageRecord;
    const auto result = model_.result();
    active_ = task; activeStage_ = Stage::Undistort;
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    worker_ = QThread::create([this, task, record, result, options, engine = engine_] {
        Outcome<UndistortResult> output = OperationError{ErrorCode::InvalidResult, "去畸变失败", record.imageId, {}};
        try {
            auto image = readImage(QString::fromUtf8(record.pathUtf8.c_str()), record.imageId);
            if (auto* error = std::get_if<OperationError>(&image)) output = *error;
            else if (std::get<cv::Mat>(image).size() != record.imageSize)
                output = OperationError{ErrorCode::InputChanged, "图片尺寸已变化，请重新导入", record.imageId, {}};
            else output = engine->undistort(std::get<cv::Mat>(image), result->solution, options);
        } catch (const std::exception& e) {
            output = OperationError{ErrorCode::InvalidResult, "后台去畸变失败", record.imageId, e.what()};
        } catch (...) { output = OperationError{ErrorCode::InvalidResult, "后台去畸变发生未知异常", record.imageId, {}}; }
        QMetaObject::invokeMethod(this, [this, task, id = record.imageId, output = std::move(output)] {
            if (!active_ || active_->taskId != task.taskId || !model_.isCurrent(task)) return;
            worker_->wait(); delete worker_; worker_ = nullptr;
            active_.reset(); cancelled_.reset();
            model_.finishTask(task);
            emit stateChanged(snapshot());
            if (auto* error = std::get_if<OperationError>(&output)) emit operationFailed(task, *error);
            else {
                const auto& value = std::get<UndistortResult>(output);
                emit undistortReady(task, id, std::make_shared<const cv::Mat>(value.image.clone()), value.newK);
            }
            emit operationFinished(task);
        }, Qt::QueuedConnection);
    });
    worker_->start();
    emit stateChanged(snapshot());
    emit progressChanged({task, Stage::Undistort, 0, 1, id, false});
}
void CalibrationController::requestCancel() {
    if (worker_ && activeStage_ == Stage::Detect) { cancelled_->store(true); return; }
    unavailable(worker_ ? "标定求解期间不可立即取消，请等待完成" : "当前没有可取消的后台任务");
}
void CalibrationController::requestSaveProject(const QString& path) {
    if(worker_ || model_.snapshot()->busy){emit operationFailed(context(),{ErrorCode::Busy,"后台任务期间不能保存项目",{}, {}});return;}
    if(path.isEmpty())return;
    ProjectArchive archive;archive.project=model_.persistentState();
    for(const auto& image:archive.project.images)archive.fingerprints[image.imageId].sha256=sourceHashes_[image.imageId];
    auto answer=ProjectRepository::save(path,std::move(archive));
    if(auto* error=std::get_if<OperationError>(&answer)){emit operationFailed(context(),*error);return;}
    auto saved=std::get<ProjectArchive>(std::move(answer));
    if(!saved.issues.empty()) {
        auto restored=model_.restore(saved.project);if(auto* error=std::get_if<OperationError>(&restored)){emit operationFailed(context(),*error);return;}
    }
    model_.markSaved();projectPath_=QFileInfo(path).absoluteFilePath();sourceHashes_.clear();
    for(const auto& entry:saved.fingerprints)sourceHashes_[entry.first]=entry.second.sha256;
    auto task=context();emit stateChanged(snapshot());
    if(auto result=model_.result())emit resultReady(task,result);
    for(const auto& error:saved.issues)emit operationFailed(task,error);
    emit projectSaved(task,projectPath_);emit operationFinished(task);
}
void CalibrationController::requestLoadProject(const QString& path) {
    if(worker_ || model_.snapshot()->busy){emit operationFailed(context(),{ErrorCode::Busy,"后台任务期间不能打开项目",{}, {}});return;}
    if(path.isEmpty())return;
    auto answer=ProjectRepository::load(path);
    if(auto* error=std::get_if<OperationError>(&answer)){emit operationFailed(context(),*error);return;}
    auto loaded=std::get<ProjectArchive>(std::move(answer));
    auto restored=model_.restore(loaded.project);if(auto* error=std::get_if<OperationError>(&restored)){emit operationFailed(context(),*error);return;}
    projectPath_=QFileInfo(path).absoluteFilePath();sourceHashes_.clear();
    for(const auto& entry:loaded.fingerprints)sourceHashes_[entry.first]=entry.second.sha256;
    auto task=context();emit stateChanged(snapshot());
    if(auto result=model_.result())emit resultReady(task,result);
    QStringList messages;
    for(const auto& error:loaded.issues){
        auto message=QString::fromStdString(error.message);
        if(error.imageId)if(const auto* image=model_.image(*error.imageId))message+="\n"+QString::fromUtf8(image->pathUtf8.c_str());
        messages<<message;emit operationFailed(task,error);
    }
    emit projectLoaded(task,projectPath_,messages);emit operationFinished(task);
}
void CalibrationController::requestExport(const QString& path, ExportKind kind) {
    if (model_.snapshot()->busy) { emit operationFailed(context(), {ErrorCode::Busy,"任务运行期间不能导出",{}, {}}); return; }
    if (!model_.snapshot()->canExport) { emit operationFailed(context(), {ErrorCode::StaleResult, "没有当前有效标定结果，不能导出", {}, {}}); return; }
    if (path.isEmpty()) return;
    const auto task=context();
    CalibrationDocument document;document.result=*model_.result();
    const auto state=model_.snapshot();
    for(const auto& view:document.result.solution.views)for(const auto& row:state->images)
        if(row.record.imageId==view.imageId)document.imagePathsUtf8.emplace(view.imageId,row.record.pathUtf8);
    Outcome<Success> answer;
    if(kind==ExportKind::ParametersYaml)answer=CalibrationSerializer::save(path,document);
    else if(kind==ExportKind::ErrorsCsv)answer=CalibrationSerializer::exportCsv(path,document);
    else answer=OperationError{ErrorCode::InvalidConfig,"不支持的导出类型",{}, {}};
    if(auto* error=std::get_if<OperationError>(&answer))emit operationFailed(task,*error);
    else { emit fileExported(task,path); emit operationFinished(task); }
}
} // namespace camcalib
