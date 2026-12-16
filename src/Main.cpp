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
    QObject::connect(import, &QAction::triggered, &window, [&] {
        controller.requestImport(QFileDialog::getOpenFileNames(&window, QStringLiteral("导入标定图片"), {},
            QStringLiteral("图片 (*.jpg *.jpeg *.png *.bmp *.tif *.tiff)")));
    });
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
        const bool hasPreview = state->previewImageId.has_value();
        remove->setEnabled(!state->busy && hasPreview);
        participate->setEnabled(!state->busy && hasPreview);
        participate->setChecked(false);
        for (const auto& row : state->images) if (state->previewImageId == row.record.imageId)
            participate->setChecked(row.record.selected);
    };
    QObject::connect(&controller, &camcalib::ControllerContract::stateChanged, &window, update);
    update(controller.snapshot());
    window.statusBar()->showMessage(QStringLiteral("请从“文件”导入图片；当前版本已完成项目管理，后台算法将在下一阶段接入"));
    window.show();
    QStringList paths;
    for (int i = 1; i < argc; ++i) paths.push_back(app.arguments().at(i));
    controller.requestImport(paths);
    return app.exec();
}
