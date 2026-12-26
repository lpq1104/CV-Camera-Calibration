// Start the Qt calibration application and connect project actions to the controller.

#include "CalibrationController.hpp"
#include "MainWindow.hpp"
#include <QApplication>
#include <QAction>
#include <QFileDialog>
#include <QMenuBar>
#include <QStatusBar>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("CameraCalibration"));
    camcalib::CalibrationController controller;
    camcalib::ui::MainWindow window(controller, false);
    auto* file = window.menuBar()->addMenu(QStringLiteral("文件"));
    auto* import = file->addAction(QStringLiteral("导入图片…"));
    import->setShortcut(QKeySequence::Open);
    QObject::connect(import, &QAction::triggered, &window, &camcalib::ui::MainWindow::importImages);
    auto* camera=file->addAction(QStringLiteral("From Camera…"));
    QObject::connect(camera,&QAction::triggered,&window,&camcalib::ui::MainWindow::importFromCamera);
    auto* remove = file->addAction(QStringLiteral("移除当前图片"));
    QObject::connect(remove, &QAction::triggered, &window, [&] {
        if (auto id = controller.snapshot()->previewImageId) controller.requestRemove(*id);
    });
    auto* participate = file->addAction(QStringLiteral("当前图片参与标定"));
    participate->setCheckable(true);
    QObject::connect(participate, &QAction::triggered, &window, [&](bool selected) {
        if (auto id = controller.snapshot()->previewImageId) controller.requestSetSelected(*id, selected);
    });
    auto update = [&](camcalib::SnapshotPtr) {
        // Preview requests can be triggered while MainWindow handles stateChanged.
        // Read the authoritative latest snapshot instead of an outer, older signal payload.
        const auto state = controller.snapshot();
        import->setEnabled(!state->busy);
        camera->setEnabled(!state->busy);
        const bool hasPreview = state->previewImageId.has_value();
        remove->setEnabled(!state->busy && hasPreview);
        participate->setEnabled(!state->busy && hasPreview);
        participate->setChecked(false);
        for (const auto& row : state->images) if (state->previewImageId == row.record.imageId)
            participate->setChecked(row.record.selected);
    };
    QObject::connect(&controller, &camcalib::ControllerContract::stateChanged, &window, update);
    update(controller.snapshot());
    window.statusBar()->showMessage(QStringLiteral("导入图片 → 设置内角点与方格边长 → 检测 → 标定 → 去畸变预览"));
    window.show();
    QStringList paths;
    for (int i = 1; i < argc; ++i) paths.push_back(app.arguments().at(i));
    if(paths.size()==1 && paths.front().endsWith(".json",Qt::CaseInsensitive))controller.requestLoadProject(paths.front());
    else controller.requestImport(paths);
    return app.exec();
}
