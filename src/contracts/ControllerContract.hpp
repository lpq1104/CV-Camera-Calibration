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
// C 发布的只读界面快照；B 根据 can* 字段启用操作，不自行维护另一套项目状态。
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
// 发布后生产者不得再修改图像缓冲；const cv::Mat 本身不能阻止底层数据被其他引用改写。
using ResultPtr = std::shared_ptr<const CalibrationResult>;
using ImagePtr = std::shared_ptr<const cv::Mat>;
using DetectionPtr = std::shared_ptr<const DetectionResult>;
enum class ExportKind { ParametersYaml, ErrorsCsv };

// C 继承此类并实现所有请求槽；B 只通过这些请求和信号连接应用逻辑。
// 公开请求和信号均在 GUI 线程处理，耗时算法由 C 转交后台 Worker。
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
    // context 携带任务 ID 和输入版本；C 先过滤过期回调，再将结果发给 B。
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

// 声明队列传参类型；实际跨线程使用前，还需由 C 注册相应元类型。
Q_DECLARE_METATYPE(camcalib::TaskContext)
Q_DECLARE_METATYPE(camcalib::ProgressInfo)
Q_DECLARE_METATYPE(camcalib::OperationError)
Q_DECLARE_METATYPE(camcalib::SnapshotPtr)
Q_DECLARE_METATYPE(camcalib::ResultPtr)
Q_DECLARE_METATYPE(camcalib::DetectionPtr)
Q_DECLARE_METATYPE(camcalib::ImagePtr)
