// Implement the camera preview dialog and save captured frames for import.

#include "CameraDialog.hpp"
#include "CameraCapture.hpp"
#include <QBuffer>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace camcalib::ui {
QString saveCameraFrame(const QImage& image,const QString& directory,QString* error) {
    if(error)error->clear();
    auto fail=[&](const QString& message){if(error)*error=message;return QString();};
    if(image.isNull())return fail(QStringLiteral("尚未收到摄像头画面，无法拍照。"));
    if(directory.isEmpty() || !QDir().mkpath(directory))return fail(QStringLiteral("无法创建照片保存目录。"));
    QByteArray bytes; QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"PNG"))return fail(QStringLiteral("照片编码失败。"));
    const auto name=QStringLiteral("camera-%1-%2.png").arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz"),QUuid::createUuid().toString(QUuid::Id128));
    const auto path=QDir(directory).absoluteFilePath(name);
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())return fail(file.errorString());
    return path;
}

CameraDialog::CameraDialog(QWidget* parent):QDialog(parent) {
    setWindowTitle(tr("从相机采集"));setObjectName("cameraDialog");resize(960,720);
    directory_=QDir::current().absoluteFilePath("captures");
    auto* layout=new QVBoxLayout(this);
    auto* bar=new QHBoxLayout;layout->addLayout(bar);
    bar->addWidget(new QLabel(tr("摄像头：")));
    devices_=new QComboBox;devices_->setObjectName("cameraDevices");bar->addWidget(devices_,1);
    refresh_=new QPushButton(tr("刷新设备"));refresh_->setObjectName("refreshCameras");bar->addWidget(refresh_);
    start_=new QPushButton(tr("开启预览"));start_->setObjectName("startCamera");bar->addWidget(start_);
#ifdef Q_OS_WIN
    auto* privacy=new QPushButton(tr("系统相机权限"));bar->addWidget(privacy);
    connect(privacy,&QPushButton::clicked,this,[]{QDesktopServices::openUrl(QUrl("ms-settings:privacy-webcam"));});
#endif
    preview_=new QLabel(tr("选择摄像头后，点击“开启预览”\n支持本机摄像头和 USB 摄像头"));
    preview_->setObjectName("cameraPreview");preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(480,270);preview_->setStyleSheet("background:#202020;color:white;");layout->addWidget(preview_,1);
    status_=new QLabel;status_->setWordWrap(true);layout->addWidget(status_);
    auto* folderBar=new QHBoxLayout;layout->addLayout(folderBar);
    folderLabel_=new QLabel(directory_);folderLabel_->setWordWrap(true);folderBar->addWidget(folderLabel_,1);
    auto* folder=new QPushButton(tr("选择保存位置…"));folderBar->addWidget(folder);
    connect(folder,&QPushButton::clicked,this,[this]{auto dir=QFileDialog::getExistingDirectory(this,tr("照片保存目录"),directory_);if(!dir.isEmpty()){directory_=dir;folderLabel_->setText(dir);}});
    photographs_=new QListWidget;photographs_->setObjectName("cameraPhotographs");photographs_->setMaximumHeight(110);
    photographs_->setViewMode(QListView::IconMode);photographs_->setIconSize({80,60});photographs_->setResizeMode(QListView::Adjust);layout->addWidget(photographs_);
    layout->addWidget(new QLabel(tr("拍照保存原始分辨率 PNG；勾选要导入的照片。关闭窗口会保留已保存文件。")));
    auto* actions=new QHBoxLayout;layout->addLayout(actions);
    capture_=new QPushButton(tr("拍照"));capture_->setObjectName("takePhoto");capture_->setEnabled(false);actions->addWidget(capture_);
    actions->addStretch();
    import_=new QPushButton(tr("导入勾选照片（0）"));import_->setObjectName("importCameraPhotos");import_->setEnabled(false);actions->addWidget(import_);
    auto* close=new QPushButton(tr("关闭"));actions->addWidget(close);
    connect(refresh_,&QPushButton::clicked,this,&CameraDialog::refreshDevices);
    connect(start_,&QPushButton::clicked,this,&CameraDialog::togglePreview);
    connect(capture_,&QPushButton::clicked,this,&CameraDialog::takePhoto);
    connect(close,&QPushButton::clicked,this,&QDialog::reject);
    connect(import_,&QPushButton::clicked,this,&QDialog::accept);
    connect(photographs_,&QListWidget::itemChanged,this,[this]{
        const auto count=capturedPaths().size();import_->setEnabled(count>0);
        import_->setText(tr("导入勾选照片（%1）").arg(count));
    });
    refreshDevices();
}
CameraDialog::~CameraDialog() { if(worker_)worker_->stop(); }
QStringList CameraDialog::capturedPaths() const {
    QStringList paths;
    for(int i=0;i<photographs_->count();++i) {
        auto* item=photographs_->item(i);if(item->checkState()==Qt::Checked)paths<<item->data(Qt::UserRole).toString();
    }
    return paths;
}
void CameraDialog::refreshDevices() {
    if(worker_)return;
    const auto previous=devices_->currentData().toString();devices_->clear();
    QString error;const auto cameras=availableCameras(&error);
    for(const auto& camera:cameras)devices_->addItem(camera.name,camera.id);
    const int index=devices_->findData(previous);if(index>=0)devices_->setCurrentIndex(index);
    start_->setEnabled(!cameras.empty());devices_->setEnabled(!cameras.empty());
    status_->setText(!error.isEmpty()?error : cameras.empty()?tr("未发现摄像头。请连接设备、检查系统权限后刷新。"):tr("发现 %1 个摄像头。切换设备前请先停止预览。").arg(cameras.size()));
}
void CameraDialog::togglePreview() {
    if(worker_) {
        stopping_=true;
        start_->setEnabled(false);capture_->setEnabled(false);
        status_->setText(tr("正在停止摄像头…"));worker_->stop();return;
    }
    if(devices_->currentIndex()<0)return;
    stopping_=false;currentFrame_=QImage();capture_->setEnabled(false);devices_->setEnabled(false);refresh_->setEnabled(false);
    status_->setText(tr("正在连接摄像头…"));start_->setText(tr("停止预览"));
    // Release the camera independently of the dialog's lifetime.
    auto* capture=new CameraCapture(devices_->currentData().toString());
    worker_=capture;
    connect(capture,&QThread::finished,capture,&QObject::deleteLater);
    connect(capture,&CameraCapture::frameReady,this,[this,capture](const QImage& image){
        if(!stopping_) {
            currentFrame_=image;preview_->setPixmap(QPixmap::fromImage(image).scaled(preview_->size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
            capture_->setEnabled(true);status_->setText(tr("实时预览 · %1 × %2 · %3").arg(image.width()).arg(image.height()).arg(devices_->currentText()));
        }
        capture->frameConsumed();
    });
    connect(capture,&CameraCapture::cameraError,this,[this](const QString& message){
        currentFrame_=QImage();capture_->setEnabled(false);preview_->setText(tr("摄像头已停止"));status_->setText(message);
    });
    connect(capture,&QThread::finished,this,[this]{
        worker_=nullptr;currentFrame_=QImage();capture_->setEnabled(false);
        start_->setEnabled(devices_->count()>0);start_->setText(tr("开启预览"));devices_->setEnabled(true);refresh_->setEnabled(true);
        preview_->setText(tr("预览已停止"));
    });
    capture->start();
}
void CameraDialog::takePhoto() {
    if(currentFrame_.isNull() || !worker_ || !capture_->isEnabled())return;
    QString error;const auto path=saveCameraFrame(currentFrame_,directory_,&error);
    if(path.isEmpty()){QMessageBox::warning(this,tr("照片保存失败"),error);return;}
    auto* item=new QListWidgetItem(QIcon(QPixmap::fromImage(currentFrame_).scaled(80,60,Qt::KeepAspectRatio,Qt::SmoothTransformation)),tr("照片 %1").arg(photographs_->count()+1),photographs_);
    item->setData(Qt::UserRole,path);item->setToolTip(path);item->setCheckState(Qt::Checked);
}
void CameraDialog::done(int result) {
    if(worker_) {
        stopping_=true;
        worker_->stop();
    }
    QDialog::done(result);
}
}
