#pragma once
#include "ProjectModel.hpp"

namespace camcalib {
class CalibrationController final : public ControllerContract {
public:
    explicit CalibrationController(QObject* parent = nullptr);
    SnapshotPtr snapshot() const override;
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
    TaskId requestId_ = 0;
    TaskContext context();
    void publish(Outcome<Success>);
    void unavailable(const char*);
    Outcome<cv::Mat> readImage(const QString&, const ImageId& = {}) const;
};
} // namespace camcalib
