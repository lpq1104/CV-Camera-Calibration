#pragma once

#include "ControllerContract.hpp"

#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;

namespace camcalib::ui {

class ImageViewer;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(ControllerContract& controller, bool simulated, QWidget* parent = nullptr);

private:
    void showSnapshot(SnapshotPtr snapshot);
    void selectImage();
    void showResult(ResultPtr result);
    void updateOverlays();
    void showMessage(const QString& message, bool failed);

    ControllerContract& controller_;
    SnapshotPtr snapshot_;
    ResultPtr result_;
    DetectionPtr detection_;
    QLabel* imageCount_ = nullptr;
    QLabel* previewName_ = nullptr;
    QLabel* previewSize_ = nullptr;
    QLabel* imageMessage_ = nullptr;
    QLabel* boardSize_ = nullptr;
    QLabel* squareSize_ = nullptr;
    QLabel* overallError_ = nullptr;
    QLabel* focalLength_ = nullptr;
    QLabel* principalPoint_ = nullptr;
    QLabel* distortion_ = nullptr;
    QListWidget* images_ = nullptr;
    ImageViewer* viewer_ = nullptr;
    QComboBox* lens_ = nullptr;
    QCheckBox* detected_ = nullptr;
    QCheckBox* projected_ = nullptr;
    ImageId currentImage_;
};

} // namespace camcalib::ui
