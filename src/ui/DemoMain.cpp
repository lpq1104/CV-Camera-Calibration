// Run the Qt interface with a demo controller backed by synthetic calibration data.

#include "MainWindow.hpp"
#include "DemoData.hpp"

#include <QApplication>

#include <algorithm>

namespace camcalib::ui {
namespace {

class DemoController final : public ControllerContract {
public:
    DemoController()
    {
        load(LensModel::Pinhole, 1);
    }

    SnapshotPtr snapshot() const override { return snapshot_; }

    void publishResult()
    {
        emit resultReady({0, snapshot_->inputRevision},
                         std::make_shared<const CalibrationResult>(data_.result));
    }

    void requestSetConfig(const CalibrationConfig& config) override
    {
        if (config.model == snapshot_->config.model) {
            return;
        }
        load(config.model, snapshot_->inputRevision + 1);
        emit stateChanged(snapshot_);
        publishResult();
    }

    void requestPreview(const ImageId& imageId) override
    {
        const auto image = std::find_if(data_.images.begin(), data_.images.end(),
            [&imageId](const ImageRecord& record) { return record.imageId == imageId; });
        if (image == data_.images.end()) {
            return;
        }

        const TaskContext context{0, snapshot_->inputRevision};
        const auto index = std::distance(data_.images.begin(), image);
        emit previewReady(context, imageId, std::make_shared<const cv::Mat>(data_.canvases.at(index)));
        const auto detection = std::find_if(data_.detections.begin(), data_.detections.end(),
            [&imageId](const DetectionResult& result) { return result.imageId == imageId; });
        if (detection != data_.detections.end()) {
            emit detectionReady(context, std::make_shared<const DetectionResult>(*detection));
        }
    }

    void requestImport(const QStringList&) override { unavailable(); }
    void requestRemove(const ImageId&) override { unavailable(); }
    void requestSetSelected(const ImageId&, bool) override { unavailable(); }
    void requestDetect() override { unavailable(); }
    void requestCalibrate() override { unavailable(); }
    void requestUndistort(const ImageId&, const UndistortOptions&) override { unavailable(); }
    void requestCancel() override { unavailable(); }
    void requestSaveProject(const QString&) override { unavailable(); }
    void requestLoadProject(const QString&) override { unavailable(); }
    void requestExport(const QString&, ExportKind) override { unavailable(); }

private:
    void load(LensModel model, Revision revision)
    {
        data_ = demo::makeDemoData(model);
        data_.result.solution.inputRevision = revision;
        auto snapshot = std::make_shared<ProjectSnapshot>();
        snapshot->inputRevision = revision;
        snapshot->config = data_.result.solution.config;
        snapshot->state = AppState::ResultValid;
        for (const auto& image : data_.images) {
            ImageRow row{image, std::nullopt, std::nullopt};
            if (data_.detectionFailure.imageId == image.imageId) {
                row.detectionError = data_.detectionFailure;
            }
            const auto& errors = data_.result.errors.perView;
            const auto error = std::find_if(errors.begin(), errors.end(),
                [&image](const ViewError& item) { return item.imageId == image.imageId; });
            if (error != errors.end()) {
                row.rmsPx = error->rmsPx;
            }
            snapshot->images.push_back(std::move(row));
        }
        snapshot_ = std::move(snapshot);
    }

    void unavailable()
    {
        emit operationFailed({0, snapshot_->inputRevision},
                             {ErrorCode::InvalidConfig, "演示仅提供模拟结果预览", std::nullopt, {}});
    }

    demo::DemoData data_;
    SnapshotPtr snapshot_;
};

} // namespace
} // namespace camcalib::ui

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    camcalib::ui::DemoController controller;
    camcalib::ui::MainWindow window(controller, true);
    controller.publishResult();
    window.show();
    return app.exec();
}
