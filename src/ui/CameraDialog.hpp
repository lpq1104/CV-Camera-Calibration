// Declare the camera capture dialog and atomic frame-saving helper.

#pragma once
#include <QDialog>
#include <QImage>
#include <QPointer>
#include <QStringList>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
namespace camcalib::ui {
class CameraCapture;
// Stores a full-resolution PNG atomically, with a unique filename.
QString saveCameraFrame(const QImage& frame,const QString& directory,QString* error=nullptr);
class CameraDialog final : public QDialog {
public:
    explicit CameraDialog(QWidget* parent=nullptr);
    ~CameraDialog() override;
    QStringList capturedPaths() const;
protected:
    void done(int result) override;
private:
    void refreshDevices();
    void togglePreview();
    void takePhoto();
    QComboBox* devices_=nullptr;
    QLabel *preview_=nullptr,*status_=nullptr,*folderLabel_=nullptr;
    QListWidget* photographs_=nullptr;
    QPushButton *start_=nullptr,*capture_=nullptr,*refresh_=nullptr,*import_=nullptr;
    QPointer<CameraCapture> worker_;
    QImage currentFrame_;
    QString directory_;
    bool stopping_=false;
};
}
