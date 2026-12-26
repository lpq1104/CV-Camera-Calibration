// Declare the application controller and its worker-task and project-management state.

#pragma once
#include "ProjectModel.hpp"
#include <QThread>
#include <atomic>
#include <map>

namespace camcalib {
class CalibrationController final : public ControllerContract {
public:
    explicit CalibrationController(QObject* parent = nullptr);
    ~CalibrationController() override;
    explicit CalibrationController(std::shared_ptr<const ICalibrationEngine> engine, QObject* parent = nullptr);
    SnapshotPtr snapshot() const override;
    void requestNewProject() override;
    void requestImport(const QStringList&) override;
    void requestRemove(const ImageId&) override;
    void requestSetSelected(const ImageId&, bool) override;
    void requestSetConfig(const CalibrationConfig&) override;
    void requestPreview(const ImageId&) override;
    void requestDetect() override;
    void requestCalibrate() override;
    void requestUndistort(const ImageId&, const UndistortOptions&) override;
    void requestCancel() override;
    void requestSaveProject(const QString&) override;
    void requestLoadProject(const QString&) override;
    void requestExport(const QString&, ExportKind) override;
private:
    ProjectModel model_;
    std::shared_ptr<const ICalibrationEngine> engine_;
    QThread* worker_ = nullptr;
    std::shared_ptr<std::atomic_bool> cancelled_;
    std::optional<TaskContext> active_;
    Stage activeStage_ = Stage::Detect;
    QString projectPath_;
    std::map<ImageId,QString> sourceHashes_;
    void startTask(Stage);
    void finish(TaskContext, std::optional<OperationError>, std::optional<CalibrationResult>);
    static Outcome<cv::Mat> readImage(const QString&, const ImageId& = {}, QString* hash = nullptr);
    TaskId requestId_ = 0;
    TaskContext context();
    void publish(Outcome<Success>);
    void unavailable(const char*);

};
} // namespace camcalib
