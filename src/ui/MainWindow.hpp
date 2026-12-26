// Declare the main calibration window, its widgets and controller integration.

#pragma once

#include "ControllerContract.hpp"

#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QDoubleSpinBox;
class QPushButton;
class QCloseEvent;
class QRadioButton;

namespace camcalib::ui {

class ImageViewer;
class ResultPlot;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(ControllerContract& controller, bool simulated, QWidget* parent = nullptr);
    void importImages();
    void importFromCamera();
protected:
    void closeEvent(QCloseEvent*) override;

private:
    void importImagePaths(const QStringList& paths);
    void showSnapshot(SnapshotPtr snapshot);
    void selectImage();
    void showResult(ResultPtr result);
    void updateOverlays();
    void showMessage(const QString& message, bool failed);

    ControllerContract& controller_;
    bool simulated_ = false;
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
    QRadioButton *standardModel_ = nullptr, *fisheyeModel_ = nullptr;
    QCheckBox* detected_ = nullptr;
    QCheckBox* projected_ = nullptr;
    ImageId currentImage_;
    QSpinBox *cols_ = nullptr, *rows_ = nullptr;
    QDoubleSpinBox *edge_ = nullptr, *fisheyeScale_ = nullptr;
    QComboBox* unit_ = nullptr;
    QPushButton *detectButton_ = nullptr, *calibrateButton_ = nullptr, *cancelButton_ = nullptr,
        *undistortButton_ = nullptr, *importButton_ = nullptr;
    ImageViewer* corrected_ = nullptr;
    std::vector<ImageId> importedIds_;
    int importTotal_ = 0;
    int importDuplicates_ = 0;
    QStringList importIssues_;
    bool importDetectionPending_ = false;
    bool calibrateAfterDetection_ = false;
    QWidget* resultPanel_ = nullptr;
    ResultPlot *errorPlot_ = nullptr, *patternPlot_ = nullptr, *cameraPlot_ = nullptr;
    QPushButton *optionsButton_ = nullptr, *exportButton_ = nullptr;
    void showOptions();
    void exportWorkspace();
    void exportMatlabScript();
    void applyConfig();
    bool saveProject(bool saveAs=false);
    bool confirmDiscard();
};

} // namespace camcalib::ui
