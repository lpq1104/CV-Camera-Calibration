#include "CalibrationController.hpp"
#include "ErrorEvaluator.hpp"
#include "CalibrationSerializer.hpp"
#include "MainWindow.hpp"
#include "ImageViewer.hpp"
#include "ResultPlots.hpp"
#include <QTabWidget>
#include <QMenu>
#include <QRadioButton>
#include <QCheckBox>
#include <QFontDatabase>
#include <QListWidget>
#include <QMouseEvent>
#include <QToolButton>
#include <QApplication>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QAction>
#include <QCloseEvent>
#include <QMessageBox>
#include <QAbstractButton>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace camcalib;
void require(bool v, const char* m) { if (!v) throw std::runtime_error(m); }
template<class P> void until(P p) {
    QElapsedTimer t; t.start();
    while (!p() && t.elapsed()<30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
    require(p(), "task timed out");
}
QStringList files(const QString& folder) {
    QStringList paths;
    for (auto name : QDir(folder).entryList({"board-*.png"}, QDir::Files, QDir::Name)) paths << folder+"/"+name;
    return paths;
}
void realPipeline(const QString& folder, LensModel lens) {
    CalibrationController c;
    camcalib::ui::MainWindow window(c, false);
    auto* lensInput = window.findChild<QComboBox*>("lensModel");
    auto* edgeInput = window.findChild<QDoubleSpinBox*>("squareSize");
    auto* detect = window.findChild<QPushButton*>("detectCorners");
    auto* calibrate = window.findChild<QPushButton*>("calibrate");
    auto* undistort = window.findChild<QPushButton*>("undistort");
    require(lensInput && edgeInput && detect && calibrate && undistort, "UI entry points");
    lensInput->setCurrentIndex(lensInput->findData(static_cast<int>(lens)));
    edgeInput->setValue(30);
    c.requestImport(files(folder));
    require(c.snapshot()->images.size()==10,"import");
    int detections=0, progress=0, ticks=0, errors=0;
    ResultPtr result;
    QObject::connect(&c,&ControllerContract::detectionReady,[&](TaskContext,DetectionPtr){++detections;});
    QObject::connect(&c,&ControllerContract::progressChanged,[&](ProgressInfo p){
        ++progress;
        require(QThread::currentThread()==QCoreApplication::instance()->thread(),"wrong callback thread");
        require(p.cancellable==(p.stage==Stage::Detect),"wrong cancellation capability");
    });
    QObject::connect(&c,&ControllerContract::operationFailed,[&](TaskContext,OperationError e){
        if(e.code!=ErrorCode::Busy){++errors; std::cerr<<e.message<<" "<<e.detail<<'\n';}
    });
    QObject::connect(&c,&ControllerContract::resultReady,[&](TaskContext,ResultPtr r){result=r;});
    QTimer timer; timer.setInterval(1); QObject::connect(&timer,&QTimer::timeout,[&]{++ticks;}); timer.start();
    detect->click(); require(c.snapshot()->busy && c.snapshot()->canCancel,"detect start");
    QCloseEvent busyClose;QApplication::sendEvent(&window,&busyClose);require(!busyClose.isAccepted(),"busy close should be deferred");
    c.requestDetect();
    c.requestSaveProject("busy-project.json");c.requestLoadProject("busy-project.json");
    auto revision=c.snapshot()->inputRevision;
    c.requestSetSelected(c.snapshot()->images[0].record.imageId,false);
    require(c.snapshot()->inputRevision==revision,"busy input changed");
    until([&]{return !c.snapshot()->busy;});
    require(detections==10 && c.snapshot()->canCalibrate,"real detection");
    calibrate->click(); require(c.snapshot()->busy && !c.snapshot()->canCancel,"solve start");
    until([&]{return !c.snapshot()->busy;});
    require(result && result->solution.views.size()==10 && errors==0,"real solve");
    require(std::abs(result->solution.openCvRmsPx-result->errors.overallRmsPx)<0.001,"independent RMS");
    require(ticks>0 && progress>=13,"event loop/progress");
    require(result->solution.inputRevision==revision && !result->solution.resultId.empty(),"result identity");
    QTemporaryDir exports;
    require(c.snapshot()->canExport,"valid result must allow export");
    c.requestExport(exports.path()+"/parameters.yml",ExportKind::ParametersYaml);
    c.requestExport(exports.path()+"/errors.csv",ExportKind::ErrorsCsv);
    auto readBack=CalibrationSerializer::load(exports.path()+"/parameters.yml");
    require(std::holds_alternative<CalibrationDocument>(readBack) && std::get<CalibrationDocument>(readBack).result.solution.K==result->solution.K,"controller YAML roundtrip");
    int corrected = 0;
    QObject::connect(&c, &ControllerContract::undistortReady, [&](TaskContext context, const ImageId&, ImagePtr image, cv::Matx33d) {
        require(context.inputRevision == revision && image && image->size() == result->solution.imageSize, "undistorted image");
        ++corrected;
    });
    require(undistort->isEnabled(), "undistort disabled after solve");
    undistort->click(); require(c.snapshot()->busy && !c.snapshot()->canCancel, "undistort not busy");
    require(!detect->isEnabled(), "detect enabled during undistort");
    until([&] { return !c.snapshot()->busy; });
    require(corrected == 1 && c.snapshot()->state == AppState::ResultValid && errors == 0, "undistort result retention");
    c.requestSaveProject(exports.path()+"/project.camcalib.json");
    require(!c.snapshot()->dirty,"real project save dirty state");
    require(!window.isWindowModified() && window.findChild<QAction*>("saveProject")->isEnabled(),"project menu/dirty indicator");
    CalibrationController restored;ResultPtr restoredResult;
    QObject::connect(&restored,&ControllerContract::resultReady,[&](TaskContext,ResultPtr r){restoredResult=r;});
    restored.requestLoadProject(exports.path()+"/project.camcalib.json");
    require(restored.snapshot()->canExport && !restored.snapshot()->dirty && restoredResult && restoredResult->solution.K==result->solution.K,"real calibration project restore");
    c.requestPreview(c.snapshot()->images[0].record.imageId);
    require(c.snapshot()->state==AppState::ResultValid,"preview invalidation");
    c.requestSetSelected(c.snapshot()->images[0].record.imageId,false);
    require(c.snapshot()->inputRevision>revision && c.snapshot()->state!=AppState::ResultValid,"result expiry");
    auto previous=QFile(exports.path()+"/parameters.yml").size();
    c.requestExport(exports.path()+"/parameters.yml",ExportKind::ParametersYaml);
    require(!c.snapshot()->canExport && QFile(exports.path()+"/parameters.yml").size()==previous,"stale export modified file");
    require(window.isWindowModified(),"dirty indicator not updated");
    auto closeChoice=[&](QMessageBox::StandardButton button) {
        QTimer::singleShot(0,[button]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))if(auto* action=box->button(button))action->click();});
        QCloseEvent event;QApplication::sendEvent(&window,&event);return event.isAccepted();
    };
    require(!closeChoice(QMessageBox::Cancel) && c.snapshot()->dirty,"cancel close lost changes");
    require(closeChoice(QMessageBox::Discard) && c.snapshot()->dirty,"discard close behavior");
    require(closeChoice(QMessageBox::Save) && !c.snapshot()->dirty,"save before close failed");
}
class Controlled final : public ICalibrationEngine {
public:
    mutable std::atomic_bool entered{false}, release{false};
    bool throws=false;
    Outcome<DetectionResult> detect(const ImageId& id,const cv::Mat& image,const CalibrationConfig&)const override {
        entered.store(true); QElapsedTimer t; t.start();
        while(!release.load() && t.elapsed()<5000) QThread::msleep(1);
        if(throws) throw std::runtime_error("injected detect exception");
        DetectionResult d{id,image.size(),{}};
        for(int r=0;r<6;++r)for(int c=0;c<9;++c)d.corners.emplace_back(100+c*10.f,100+r*10.f);
        return d;
    }
    Outcome<CalibrationSolution> calibrate(const std::vector<CalibrationView>&,const CalibrationConfig&)const override {
        throw std::runtime_error("injected solve exception");
    }
    Outcome<UndistortResult> undistort(const cv::Mat&,const CalibrationSolution&,const UndistortOptions&)const override {
        return OperationError{ErrorCode::InvalidResult,"unused",{}, {}};
    }
};
void lifecycle(const QString& folder) {
    auto engine=std::make_shared<Controlled>(); CalibrationController c(engine);
    c.requestImport(files(folder)); int cancelled=0,failures=0;
    QObject::connect(&c,&ControllerContract::operationFailed,[&](TaskContext,OperationError e){
        if(e.code==ErrorCode::Cancelled)++cancelled;
        if(e.code==ErrorCode::CalibrationFailed)++failures;
    });
    c.requestDetect(); until([&]{return engine->entered.load();}); c.requestCancel();
    require(c.snapshot()->busy,"premature cancellation"); engine->release.store(true);
    until([&]{return !c.snapshot()->busy;}); int successes=0;
    const auto cancelledState = c.snapshot();
    for(auto row:cancelledState->images)if(row.record.detectionState==DetectionState::Success)++successes;
    require(cancelled==1 && successes==1,"cancel lost completed view");
    CalibrationConfig cfg; cfg.squareSize=30; c.requestSetConfig(cfg);
    c.requestDetect(); until([&]{return !c.snapshot()->busy;});
    require(c.snapshot()->canCalibrate,"cancel retry");
    c.requestCalibrate(); until([&]{return !c.snapshot()->busy;});
    require(failures==1 && c.snapshot()->state==AppState::Failed,"solve exception boundary");
    engine->throws=true; c.requestDetect(); until([&]{return !c.snapshot()->busy;});
    require(failures==2,"detect exception boundary");
    engine->throws=false; c.requestDetect(); until([&]{return !c.snapshot()->busy;});
    require(c.snapshot()->canCalibrate,"failure retry");
    const auto missing = c.snapshot()->images.back().record;
    require(QFile::remove(QString::fromUtf8(missing.pathUtf8.c_str())), "remove temporary fixture");
    c.requestDetect(); until([&]{return !c.snapshot()->busy;});
    const auto failedRow = c.snapshot()->images.back();
    require(failedRow.detectionError && failedRow.detectionError->imageId == missing.imageId
        && failedRow.detectionError->code == ErrorCode::ImageReadFailed && c.snapshot()->canCalibrate,
        "per-image failure should not abort other views");
    engine->entered.store(false); engine->release.store(false);
    auto closing=std::make_unique<CalibrationController>(engine);
    closing->requestImport(files(folder)); closing->requestDetect();
    until([&]{return engine->entered.load();});
    std::thread release([engine]{QThread::msleep(30);engine->release.store(true);});
    closing.reset(); release.join(); QCoreApplication::processEvents();
}
void rms() {
    ViewProjection a,b;a.imageId="a";b.imageId="b";
    a.observed={{0,0}};a.projected={{3,4}};
    b.observed={{0,0},{0,0},{0,0}};b.projected=b.observed;
    auto result=evaluateErrors({a,b});
    require(std::holds_alternative<ErrorSummary>(result) && std::get<ErrorSummary>(result).overallRmsPx==2.5,"weighted RMS");
    require(std::holds_alternative<OperationError>(evaluateErrors({a,a})),"duplicate error IDs");
}
void viewerInteractions() {
    camcalib::ui::ImageViewer viewer; viewer.resize(500,400);
    int opened=0; viewer.onOpenImages=[&]{++opened;};
    auto click=[&](QPointF point) {
        QMouseEvent event(QEvent::MouseButtonPress,point,point,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(&viewer,&event);
    };
    click({250,200}); require(opened==1,"empty preview opens import");
    viewer.setImage(cv::Mat(200,200,CV_8UC3,cv::Scalar(0,0,255)));
    viewer.setTool(camcalib::ui::ImageViewer::Tool::ZoomIn,QCursor(Qt::CrossCursor));
    click({250,200}); require(viewer.zoomFactor()>1,"click zooms in");
    viewer.setTool(camcalib::ui::ImageViewer::Tool::ZoomOut,QCursor(Qt::CrossCursor));
    click({250,200}); require(std::abs(viewer.zoomFactor()-1)<1e-9,"zoom out reverses zoom in");
    auto before=viewer.grab().toImage();
    viewer.setTool(camcalib::ui::ImageViewer::Tool::Pan,QCursor(Qt::OpenHandCursor));
    click({250,200});
    QMouseEvent move(QEvent::MouseMove,QPointF(310,200),QPointF(310,200),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&viewer,&move);
    require(before!=viewer.grab().toImage(),"drag changes rendered image position");
    viewer.clearImage(); click({250,200}); require(opened==2,"cleared preview opens import");
    CalibrationController controller; camcalib::ui::MainWindow window(controller,false);
    auto* canvas=static_cast<camcalib::ui::ImageViewer*>(window.findChild<QWidget*>("previewCanvas"));
    canvas->setImage(cv::Mat(200,200,CV_8UC3,cv::Scalar(0,0,255)));
    for(const char* name : {"zoomIn","zoomOut","pan"}) {
        auto* button=window.findChild<QToolButton*>(name);
        require(button && !button->icon().isNull(),"embedded tool icon");
        const auto zoomBefore=canvas->zoomFactor(); button->click();
        require(canvas->zoomFactor()==zoomBefore,"selecting zoom tool must not change image scale");
        require(button->icon().pixmap(30,30).toImage().pixelColor(0,0).alpha()==0,"transparent tool background");
        require(canvas->cursor().shape()==Qt::BitmapCursor,"tool bitmap cursor");
    }
    require(!window.findChild<QPushButton*>("detectCorners")->isHidden(),"detection entry visible");
    viewer.setImage(cv::Mat(200,200,CV_8UC3,cv::Scalar(0,0,255)));
    viewer.setPoints({{100,100}},{});
    const auto marked=viewer.grab().toImage();
    bool originFound=false;
    for(int y=0;y<marked.height();++y) for(int x=0;x<marked.width();++x)
        if(marked.pixelColor(x,y)==QColor("#a56735")) originFound=true;
    require(originFound,"brown origin square");
}
void manualCalibration(const QString& folder) {
    CalibrationController controller; camcalib::ui::MainWindow window(controller,false);
    window.findChild<QDoubleSpinBox*>("squareSize")->setValue(30);
    controller.requestImport(files(folder));
    QCoreApplication::processEvents();
    require(!controller.snapshot()->busy && !controller.snapshot()->canCalibrate,"import waits for manual start");
    auto* calibrate=window.findChild<QPushButton*>("calibrate");
    require(calibrate->isEnabled(),"manual calibrate enabled before detection");
    calibrate->click();
    require(controller.snapshot()->busy,"manual calibration starts detection");
    until([&]{return !controller.snapshot()->busy;});
    require(controller.snapshot()->state==AppState::ResultValid,"manual detection then calibration result");
    auto* panel=window.findChild<QWidget*>("calibrationResultPanel");
    require(panel && !panel->isHidden(),"result panel visible after calibration");
    auto* exportButton=window.findChild<QPushButton*>("exportCameraParameters");
    require(exportButton && exportButton->isEnabled() && exportButton->menu()->actions().size()==2,"export menu enabled after calibration");
    auto* tabs=window.findChild<QTabWidget*>("extrinsicsTabs");require(tabs && tabs->count()==2,"two extrinsic views");
    auto* plot=static_cast<camcalib::ui::ResultPlot*>(window.findChild<QWidget*>("reprojectionErrors"));
    require(plot && plot->result && !plot->grab().isNull(),"real result error plot renders");
    window.show();QCoreApplication::processEvents();
    if(!qEnvironmentVariableIsEmpty("CAMCALIB_UI_CAPTURE")) {
        window.grab().save(qEnvironmentVariable("CAMCALIB_UI_CAPTURE"));
        tabs->setCurrentIndex(1);QCoreApplication::processEvents();
        window.grab().save(qEnvironmentVariable("CAMCALIB_UI_CAPTURE")+"-camera.png");tabs->setCurrentIndex(0);
    }
    for(int i=0;i<2;++i){
        tabs->setCurrentIndex(i);QCoreApplication::processEvents();auto* canvas=tabs->widget(i);
        auto original=canvas->grab().toImage();QPointF center(canvas->width()/2.,canvas->height()/2.);
        QMouseEvent press(QEvent::MouseButtonPress,center,center,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&press);
        QMouseEvent move(QEvent::MouseMove,center+QPointF(35,15),center+QPointF(35,15),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&move);require(original!=canvas->grab().toImage(),"3D camera rotates");
        QMouseEvent reset(QEvent::MouseButtonDblClick,center,center,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&reset);require(original==canvas->grab().toImage(),"3D double click resets camera");
    }
    QTimer::singleShot(0,[&] {
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());require(menu,"options popup");
        menu->findChild<QRadioButton*>("radialTwo")->setChecked(true);
        menu->findChild<QCheckBox*>("tangentialDistortion")->setChecked(false);menu->close();
    });
    window.findChild<QPushButton*>("calibrationOptions")->click();
    require(controller.snapshot()->config.solver.radialCoefficients==2 && !controller.snapshot()->config.solver.tangentialDistortion,"options commit to solver config");
    require(panel->isHidden() && !exportButton->isEnabled(),"changing options invalidates old results");
    calibrate->click();until([&]{return !controller.snapshot()->busy;});
    require(controller.snapshot()->state==AppState::ResultValid,"recalibration with two radial coefficients");
    require(plot->result->solution.D[4]==0 && plot->result->solution.D[2]==0 && plot->result->solution.D[3]==0,"solver applies radial/tangential flags");
    window.hide();
}
void removeImageMenu(const QString& folder) {
    CalibrationController controller;camcalib::ui::MainWindow window(controller,false);
    controller.requestImport(files(folder));window.show();QCoreApplication::processEvents();
    auto* list=window.findChild<QListWidget*>("calibrationImages");require(list && list->count()==10,"remove fixture list");
    const auto removedId=list->item(3)->data(Qt::UserRole).toString().toStdString();
    const auto beforeRemoval=controller.snapshot();
    QString removedPath;for(const auto& row:beforeRemoval->images)if(row.record.imageId==removedId)removedPath=QString::fromStdString(row.record.pathUtf8);
    require(!removedPath.isEmpty() && QFile::exists(removedPath),"remove source fixture exists");
    list->scrollToItem(list->item(3));QCoreApplication::processEvents();QPoint point=list->visualItemRect(list->item(3)).center();
    QTimer::singleShot(0,[&]{auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());require(menu,"image context menu");
        auto actions=menu->actions();require(actions.size()==1 && actions[0]->text()=="Remove" && actions[0]->isEnabled(),"remove entry");actions[0]->trigger();menu->close();});
    QMetaObject::invokeMethod(list,"customContextMenuRequested",Qt::DirectConnection,Q_ARG(QPoint,point));
    require(list->count()==9 && controller.snapshot()->images.size()==9,"remove updates list and controller");
    const auto afterRemoval=controller.snapshot();
    for(const auto& row:afterRemoval->images)require(row.record.imageId!=removedId,"right-clicked image removed");
    require(QFile::exists(removedPath),"remove must preserve original file");window.hide();
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
#ifdef _WIN32
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeui.ttf");
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
#endif
    try {
        require(argc==2,"renderer argument"); QTemporaryDir dir; require(dir.isValid(),"temp dir");
        require(QProcess::execute(app.arguments()[1],{dir.path()})==0,"fixture renderer");
        viewerInteractions();removeImageMenu(dir.path()+"/pinhole");manualCalibration(dir.path()+"/pinhole");rms();realPipeline(dir.path()+"/pinhole",LensModel::Pinhole);
        realPipeline(dir.path()+"/fisheye",LensModel::Fisheye);lifecycle(dir.path()+"/pinhole");
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Background pipeline and lifecycle checks passed\n";
}
