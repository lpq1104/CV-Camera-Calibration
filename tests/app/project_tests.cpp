#include "CalibrationController.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <opencv2/imgcodecs.hpp>
#include <iostream>
#include <stdexcept>

using namespace camcalib;
void require(bool yes, const char* message) { if (!yes) throw std::runtime_error(message); }
template<class T> void ok(const Outcome<T>& value) {
    if (auto* e = std::get_if<OperationError>(&value)) throw std::runtime_error(e->message);
}
template<class T> void fails(const Outcome<T>& value, ErrorCode code) {
    const auto* e = std::get_if<OperationError>(&value);
    require(e && e->code == code, "unexpected error code");
}
void lifecycle(LensModel lens) {
    ProjectModel model;
    require(model.snapshot()->state == AppState::Empty, "initial state");
    fails(model.beginTask(Stage::Detect), ErrorCode::InvalidImage);
    CalibrationConfig config;
    config.model = lens; config.squareSize = 21.4;
    ok(model.setConfig(config));
    std::vector<ImageRecord> images;
    for (int i = 0; i < 2; ++i) images.push_back({"id" + std::to_string(i), "fixture" + std::to_string(i), {640,480}});
    ok(model.addImages(images));
    auto old = model.snapshot();
    fails(model.addImages(images), ErrorCode::DuplicateImageId);
    require(model.snapshot()->inputRevision == old->inputRevision, "failed mutation revised inputs");
    auto detect = std::get<TaskContext>(model.beginTask(Stage::Detect));
    fails(model.beginTask(Stage::Detect), ErrorCode::Busy);
    fails(model.removeImage("id0"), ErrorCode::Busy);
    fails(model.setConfig(config), ErrorCode::Busy);
    fails(model.setSelected("id0", false), ErrorCode::Busy);
    fails(model.setPreview("id0"), ErrorCode::Busy);
    fails(model.applyDetection({detect.taskId+1,detect.inputRevision}, "id0", DetectionResult{}), ErrorCode::StaleResult);
    CalibrationResult result;
    result.solution.config = config; result.solution.imageSize = {640,480};
    result.solution.resultId = "test-result";
    result.solution.K = {400,0,320,0,400,240,0,0,1};
    result.solution.D.resize(lens == LensModel::Pinhole ? 5 : 4);
    result.solution.inputRevision = detect.inputRevision;
    result.solution.openCvRmsPx = result.errors.overallRmsPx = 0.5;
    for (const auto& image : images) {
        DetectionResult detected{image.imageId, image.imageSize, {}};
        for (int row = 0; row < 6; ++row) for (int col = 0; col < 9; ++col)
            detected.corners.emplace_back(100.0f + col*10, 100.0f + row*10);
        ok(model.applyDetection(detect, image.imageId, detected));
        ViewProjection view;
        view.imageId = image.imageId; view.rvec = {0,0,0}; view.tvecMm = {0,0,500};
        view.observed = detected.corners; view.projected = view.observed;
        for (auto& p : view.projected) p.x += 0.5f;
        result.solution.views.push_back(view);
        result.errors.perView.push_back({image.imageId,54,0.5});
    }
    ok(model.finishTask(detect));
    require(model.snapshot()->canCalibrate, "two detections should permit calibration");
    auto solve = std::get<TaskContext>(model.beginTask(Stage::Calibrate));
    auto invalid = result;
    invalid.solution.views[1].imageId = "id0";
    fails(model.acceptResult(solve, invalid), ErrorCode::InvalidResult);
    invalid = result; invalid.solution.inputRevision++;
    fails(model.acceptResult(solve, invalid), ErrorCode::StaleResult);
    ok(model.acceptResult(solve, result));
    result.solution.K(0,0) = -1;
    require(model.result()->solution.K(0,0) == 400, "result copy aliases input");
    require(model.snapshot()->canExport && model.snapshot()->state == AppState::ResultValid, "valid result state");
    auto valid = model.snapshot();
    ok(model.setPreview("id1")); ok(model.setConfig(config)); ok(model.setSelected("id1", true));
    require(model.snapshot()->inputRevision == valid->inputRevision && model.snapshot()->canExport, "preview/no-op invalidated result");
    ok(model.setSelected("id0", false));
    require(!model.result() && !model.snapshot()->canExport && !model.snapshot()->images[0].rmsPx, "selection must invalidate result/RMS");
    require(valid->canExport && valid->images[0].rmsPx.has_value(), "old snapshot mutated");
    require(!model.snapshot()->canCalibrate, "one selected detection must not permit calibration");
    fails(model.beginTask(Stage::Calibrate), ErrorCode::InsufficientViews);
    fails(model.acceptResult(solve, result), ErrorCode::StaleResult);
    ok(model.setSelected("id0", true));
    result.solution.K(0,0) = 400;
    result.solution.inputRevision = model.snapshot()->inputRevision;
    auto solveAgain = std::get<TaskContext>(model.beginTask(Stage::Calibrate));
    fails(model.finishTask(solve), ErrorCode::StaleResult);
    ok(model.acceptResult(solveAgain, result));
    config.innerCols = 8; ok(model.setConfig(config));
    require(!model.result() && !model.snapshot()->canExport, "config change retained result");
    require(!model.detection("id1") && model.snapshot()->images[1].record.detectionState == DetectionState::NotRun, "board change retained corners");
    auto rev = model.snapshot()->inputRevision;
    config.squareSize = -1; fails(model.setConfig(config), ErrorCode::InvalidConfig);
    require(model.snapshot()->inputRevision == rev, "invalid config mutated state");
    ok(model.removeImage("id1"));
    require(!model.snapshot()->previewImageId && model.snapshot()->dirty, "removed preview/dirty state");
}
void failureAndRetry() {
    ProjectModel model;
    ok(model.addImages({{"one","fixture",{640,480}}}));
    require(model.snapshot()->canDetect && !model.snapshot()->canCalibrate, "unknown physical size readiness");
    auto task = std::get<TaskContext>(model.beginTask(Stage::Detect));
    ok(model.applyDetection(task, "one", OperationError{ErrorCode::CornersNotFound,"no corners",{}, {}}));
    ok(model.finishTask(task, OperationError{ErrorCode::Cancelled,"cancelled",{}, {}}));
    require(!model.snapshot()->busy && model.snapshot()->images[0].detectionError.has_value(), "cancel lost completed records");
    fails(model.finishTask(task), ErrorCode::StaleResult);
    auto retry = std::get<TaskContext>(model.beginTask(Stage::Detect));
    require(!model.snapshot()->images[0].detectionError, "retry retained failure");
    ok(model.finishTask(retry, OperationError{ErrorCode::IoFailed,"failed",{}, {}}));
    require(model.snapshot()->state == AppState::Failed && model.snapshot()->canDetect, "failure must permit retry");
}
void controllerImport() {
    QTemporaryDir dir; require(dir.isValid(), "temporary directory");
    const auto path = dir.path() + QString::fromUtf8("/中文 空格.png");
    std::vector<uchar> png;
    cv::imencode(".png", cv::Mat(20,30,CV_8UC3,cv::Scalar(20,40,60)), png);
    QFile file(path); require(file.open(QIODevice::WriteOnly), "fixture open");
    require(file.write(reinterpret_cast<const char*>(png.data()), png.size()) == static_cast<qint64>(png.size()), "fixture write");
    file.close();
    CalibrationController controller;
    int previews = 0, errors = 0;
    QObject::connect(&controller, &ControllerContract::previewReady, [&](TaskContext, ImageId, ImagePtr image) {
        require(image && image->size() == cv::Size(30,20), "preview size"); ++previews;
    });
    QObject::connect(&controller, &ControllerContract::operationFailed, [&](TaskContext, OperationError) { ++errors; });
    controller.requestImport({path,path,dir.path()+"/missing.png"});
    auto state = controller.snapshot();
    require(state->images.size() == 1 && errors == 1, "partial import/duplicate suppression");
    const auto id = state->images[0].record.imageId;
    require(!id.empty() && id != state->images[0].record.pathUtf8, "ID must not equal path");
    controller.requestPreview(id);
    require(previews == 1 && controller.snapshot()->inputRevision == state->inputRevision, "preview revised inputs");
    controller.requestExport("unused.yml", ExportKind::ParametersYaml);
    require(errors == 2 && !controller.snapshot()->canExport, "export without result");
    controller.requestRemove(id);
    require(controller.snapshot()->state == AppState::Empty, "remove final image");
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    try { lifecycle(LensModel::Pinhole); lifecycle(LensModel::Fisheye); failureAndRetry(); controllerImport(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    std::cout << "Application state, revision, task freshness and import checks passed\n";
}
