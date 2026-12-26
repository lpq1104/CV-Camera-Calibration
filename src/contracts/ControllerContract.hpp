// Define UI snapshots, request slots and signals shared by controllers and views.

#pragma once
#include "CalibrationContracts.hpp"
#include <QObject>
#include <QMetaType>
#include <QString>
#include <QStringList>

namespace camcalib {
struct ImageRow {
    ImageRecord record;
    std::optional<OperationError> detectionError;
    std::optional<double> rmsPx;
};
// Read-only controller snapshot; the UI uses can* fields to enable available actions.
struct ProjectSnapshot {
    Revision inputRevision = 0;
    CalibrationConfig config;
    std::vector<ImageRow> images;
    AppState state = AppState::Empty;
    bool busy = false;
    bool dirty = false;
    bool canDetect = false;
    bool canCalibrate = false;
    bool canExport = false;
    bool canCancel = false;
    bool canSave = false;
    std::optional<ImageId> previewImageId;
    std::string projectPathUtf8;
};
using SnapshotPtr = std::shared_ptr<const ProjectSnapshot>;
// Producers must not modify published buffers; const cv::Mat cannot prevent writes through other references.
using ResultPtr = std::shared_ptr<const CalibrationResult>;
using ImagePtr = std::shared_ptr<const cv::Mat>;
using DetectionPtr = std::shared_ptr<const DetectionResult>;
enum class ExportKind { ParametersYaml, ErrorsCsv };

// Controllers implement request slots; the UI communicates through requests and signals.
// Handle public requests/signals on the GUI thread and delegate algorithms to a worker.
class ControllerContract : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~ControllerContract() override = default;
    virtual SnapshotPtr snapshot() const = 0;
public slots:
    virtual void requestNewProject() {}
    virtual void requestImport(const QStringList& paths) = 0;
    virtual void requestRemove(const ImageId& imageId) = 0;
    virtual void requestSetSelected(const ImageId& imageId, bool selected) = 0;
    virtual void requestSetConfig(const CalibrationConfig& config) = 0;
    virtual void requestPreview(const ImageId& imageId) = 0;
    virtual void requestDetect() = 0;
    virtual void requestCalibrate() = 0;
    virtual void requestUndistort(const ImageId& imageId, const UndistortOptions& options) = 0;
    virtual void requestCancel() = 0;
    virtual void requestSaveProject(const QString& path) = 0;
    virtual void requestLoadProject(const QString& path) = 0;
    virtual void requestExport(const QString& path, ExportKind kind) = 0;
signals:
    // Task IDs and input revisions let the controller discard stale worker callbacks.
    void stateChanged(camcalib::SnapshotPtr snapshot);
    void progressChanged(camcalib::ProgressInfo progress);
    void detectionReady(camcalib::TaskContext context, camcalib::DetectionPtr detection);
    void resultReady(camcalib::TaskContext context, camcalib::ResultPtr result);
    void previewReady(camcalib::TaskContext context, camcalib::ImageId imageId,
                      camcalib::ImagePtr original);
    void undistortReady(camcalib::TaskContext context, camcalib::ImageId imageId,
                        camcalib::ImagePtr image, cv::Matx33d newK);
    void operationFailed(camcalib::TaskContext context, camcalib::OperationError error);
    void operationFinished(camcalib::TaskContext context);
    void fileExported(camcalib::TaskContext context, const QString& path);
    void projectSaved(camcalib::TaskContext context, const QString& path);
    void projectLoaded(camcalib::TaskContext context, const QString& path, const QStringList& issues);
};
} // namespace camcalib

// Declare queued payload types; register them before their first cross-thread use.
Q_DECLARE_METATYPE(camcalib::TaskContext)
Q_DECLARE_METATYPE(camcalib::ProgressInfo)
Q_DECLARE_METATYPE(camcalib::OperationError)
Q_DECLARE_METATYPE(camcalib::SnapshotPtr)
Q_DECLARE_METATYPE(camcalib::ResultPtr)
Q_DECLARE_METATYPE(camcalib::DetectionPtr)
Q_DECLARE_METATYPE(camcalib::ImagePtr)
