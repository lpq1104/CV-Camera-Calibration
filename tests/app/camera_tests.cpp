#include "CameraDialog.hpp"
#include "CameraCapture.hpp"
#include "CalibrationController.hpp"
#include "MainWindow.hpp"
#include <QApplication>
#include <QComboBox>
#include <QListWidget>
#include <QLabel>
#include <QFile>
#include <QFileInfo>
#include <QPushButton>
#include <QTemporaryDir>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include <QFontDatabase>
#include <iostream>
#include <stdexcept>
using namespace camcalib::ui;
void check(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
#ifdef Q_OS_WIN
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/segoeui.ttf");
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/msyh.ttc");
    app.setFont(QFont("Segoe UI",9));
#endif
    try {
        QTemporaryDir directory;check(directory.isValid(),"temporary directory");
        QImage frame(640,480,QImage::Format_RGB32);frame.fill(QColor(10,80,180));
        QString error;
        const auto first=saveCameraFrame(frame,directory.path()+QString::fromUtf8("/中文 照片"),&error);
        check(!first.isEmpty() && error.isEmpty(),"frame save failed");
        const QImage restored(first);
        check(restored.size()==frame.size() && restored.pixelColor(320,240)==frame.pixelColor(320,240),"capture resized or changed pixels");
        const auto second=saveCameraFrame(frame,QFileInfo(first).absolutePath(),&error);
        check(!second.isEmpty() && second!=first && QFileInfo::exists(first),"capture overwrote existing photograph");
        check(saveCameraFrame({},directory.path(),&error).isEmpty() && !error.isEmpty(),"empty capture accepted");
        check(saveCameraFrame(frame,first,&error).isEmpty() && !error.isEmpty(),"invalid destination accepted");
        CameraCapture invalid(QStringLiteral("nonexistent-camera-for-regression-test"));
        QEventLoop loop;int errors=0,frames=0;
        QObject::connect(&invalid,&CameraCapture::cameraError,&loop,[&]{++errors;});
        QObject::connect(&invalid,&CameraCapture::frameReady,&loop,[&]{++frames;invalid.frameConsumed();});
        QObject::connect(&invalid,&QThread::finished,&loop,&QEventLoop::quit);
        QTimer::singleShot(10000,&loop,&QEventLoop::quit);
        invalid.start();loop.exec();invalid.stop();invalid.wait();
        check(errors==1 && frames==0,"invalid camera lifecycle failed");
        CameraDialog dialog;
        auto* capture=dialog.findChild<QPushButton*>("takePhoto");
        check(capture && !capture->isEnabled(),"camera may capture before first frame");
        check(!dialog.findChild<QPushButton*>("importCameraPhotos")->isEnabled() && dialog.capturedPaths().isEmpty(),"empty capture import enabled");
        auto* combo=dialog.findChild<QComboBox*>("cameraDevices");
        check(combo && dialog.findChild<QPushButton*>("startCamera")->isEnabled()==(combo->count()>0),"camera enumeration state mismatch");
        const auto labels=dialog.findChildren<QLabel*>();
        bool hasDefaultDirectory=false;
        for(const auto* label:labels)
            hasDefaultDirectory |= label->text()==QDir::current().absoluteFilePath("data/camera");
        check(hasDefaultDirectory,"wrong default camera directory");
        {
            CameraDialog importing;
            auto* devices=importing.findChild<QComboBox*>("cameraDevices");
            devices->addItem("Regression test","nonexistent-camera-for-import-test");
            devices->setCurrentIndex(devices->count()-1);
            auto* start=importing.findChild<QPushButton*>("startCamera");
            start->setEnabled(true);
            start->click();
            auto* photos=importing.findChild<QListWidget*>("cameraPhotographs");
            auto* photo=new QListWidgetItem("Captured fixture",photos);
            photo->setData(Qt::UserRole,first);
            photo->setCheckState(Qt::Checked);
            auto* import=importing.findChild<QPushButton*>("importCameraPhotos");
            import->click();
            check(importing.result()==QDialog::Accepted && importing.capturedPaths()==QStringList{first},
                "camera import waited for worker instead of returning the selected photo");
        }
        camcalib::CalibrationController controller;
        MainWindow window(controller,false);window.show();app.processEvents();
        auto* ribbon=window.findChild<QWidget*>("ribbon");check(ribbon,"missing toolbar");
        if(app.arguments().size()==2) {
            QDir output(app.arguments()[1]);check(output.mkpath("."),"screenshot directory");
            check(window.grab().save(output.filePath("toolbar.png")),"toolbar screenshot failed");
            dialog.show();app.processEvents();
            check(dialog.grab().save(output.filePath("camera.png")),"camera screenshot failed");
        }
        for(auto* button:ribbon->findChildren<QPushButton*>()) {
            if(button->text().isEmpty())continue;
            for(const auto& line:button->text().split('\n')) {
                if(button->width()<button->fontMetrics().horizontalAdvance(line)+6)
                    std::cerr<<button->text().toStdString()<<": width="<<button->width()<<", text="<<button->fontMetrics().horizontalAdvance(line)<<'\n';
                check(button->width()>=button->fontMetrics().horizontalAdvance(line)+6,"toolbar button clips text horizontally");
            }
            if(button->text().contains('\n'))
                check(button->height()>=46+button->fontMetrics().lineSpacing()*2,"toolbar button clips text vertically");
        }
        // Device enumeration does not open a camera or take any photographs.
        std::cout<<"PASS: full-resolution PNG, unique files, invalid destination, initial UI; enumerated devices="<<combo->count()<<'\n';
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    return 0;
}
