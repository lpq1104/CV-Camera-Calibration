// Declare camera enumeration and the threaded frame-capture interface.

#pragma once
#include <QImage>
#include <QThread>
#include <QVector>
#include <atomic>
#include <memory>

namespace camcalib::ui {
struct CameraDevice { QString name; QString id; };
QVector<CameraDevice> availableCameras(QString* error = nullptr);

// Only the capture thread reads video frames. The GUI owns detached QImages.
class CameraCapture final : public QThread {
    Q_OBJECT
public:
    explicit CameraCapture(QString deviceId, QObject* parent = nullptr);
    ~CameraCapture() override;
    void stop();
    void frameConsumed() { pendingFrame_ = false; }
signals:
    void frameReady(QImage image);
    void cameraError(QString message);
protected:
    void run() override;
private:
    QString deviceId_;
    std::atomic_bool stopped_{false}, pendingFrame_{false};
    struct SampleState;
    std::shared_ptr<SampleState> samples_;
};
}
