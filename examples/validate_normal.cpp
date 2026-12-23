#include "CalibrationController.hpp"
#include "MainWindow.hpp"
#include "ErrorEvaluator.hpp"
#include "CalibrationSerializer.hpp"
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QPushButton>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <stdexcept>
#include <map>
using namespace camcalib;
void check(bool v, const char* m) { if (!v) throw std::runtime_error(m); }
template<class T> T value(Outcome<T> answer) {
    if (auto* e = std::get_if<OperationError>(&answer)) throw std::runtime_error(e->message+": "+e->detail);
    return std::get<T>(std::move(answer));
}
void wait(CalibrationController& c) {
    QElapsedTimer t; t.start();
    while (c.snapshot()->busy && t.elapsed()<120000) { QApplication::processEvents(); QThread::msleep(1); }
    check(!c.snapshot()->busy,"task timeout");
}
QJsonArray vector(const cv::Vec3d& v) { return {v[0],v[1],v[2]}; }
void write(const QString& path, const QByteArray& bytes) {
    QFile f(path); check(f.open(QIODevice::WriteOnly),"output open"); check(f.write(bytes)==bytes.size(),"output write");
}
int main(int argc, char** argv) {
    QApplication app(argc,argv);
    try {
        check(argc==4 || argc==5,"Usage: calibration_validate_normal <normal-dir> <manifest.json> <new-output-dir> [project-file]");
        auto args=app.arguments(); QString input=QDir(args[1]).absolutePath(), output=QDir(args[3]).absolutePath();
        check(!QFile::exists(output),"output must not exist");
        QFile manifestFile(args[2]); check(manifestFile.open(QIODevice::ReadOnly),"manifest read");
        auto manifestBytes=manifestFile.readAll(); auto manifest=QJsonDocument::fromJson(manifestBytes).object();
        check(manifest["model"].toString()=="pinhole","only pinhole supported by this experiment");
        CalibrationConfig config; config.innerCols=manifest["innerCols"].toInt(); config.innerRows=manifest["innerRows"].toInt();
        config.squareSize=manifest["squareSizeMm"].toDouble();
        auto engine=makeCalibrationEngine();
        QJsonArray audit; QStringList training; QSet<QString> seen;
        std::map<std::string,cv::Mat> images; std::map<std::string,DetectionResult> detections;
        for (auto split : {"train","validation"}) for (auto item:manifest[split].toArray()) {
            auto name=item.toString(); check(!seen.contains(name) && QFileInfo(name).fileName()==name,"invalid/duplicate input"); seen.insert(name);
            QFile f(input+"/"+name); check(f.open(QIODevice::ReadOnly),"image open"); auto bytes=f.readAll();
            std::vector<uchar> buffer(bytes.begin(),bytes.end()); auto image=cv::imdecode(buffer,cv::IMREAD_COLOR);
            check(!image.empty(),"image decode");
            auto detected=value(engine->detect(name.toStdString(),image,config));
            audit.append(QJsonObject{{"file",name},{"split",split},{"width",image.cols},{"height",image.rows},
                {"corners",static_cast<int>(detected.corners.size())},{"sha256",QString(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}});
            images[name.toStdString()]=image; detections[name.toStdString()]=detected;
            if (QString(split)=="train") training<<input+"/"+name;
        }
        // The manifest defines this experiment; additional photographs in the
        // same directory must not silently enter fitting or validation.
        const auto jpgs = QDir(input).entryList({"*.jpg"},QDir::Files);
        for (const auto& name : jpgs) {
            if (!seen.contains(name))
                std::cout << "Ignoring image outside manifest: " << name.toStdString() << '\n';
        }
        CalibrationController controller; camcalib::ui::MainWindow window(controller,false);
        QStringList failures;
        QObject::connect(&controller,&ControllerContract::operationFailed,[&](TaskContext,OperationError e){failures<<QString::fromStdString(e.message);});
        ResultPtr result;
        QObject::connect(&controller,&ControllerContract::resultReady,[&](TaskContext,ResultPtr r){result=r;});
        controller.requestSetConfig(config); controller.requestImport(training);
        window.findChild<QPushButton*>("detectCorners")->click(); wait(controller);
        check(controller.snapshot()->canCalibrate,"training detection incomplete");
        window.findChild<QPushButton*>("calibrate")->click(); wait(controller);
        check(result && failures.empty(),"desktop training failed");
        bool preview=false;
        QObject::connect(&controller,&ControllerContract::undistortReady,[&](TaskContext,const ImageId&,ImagePtr,cv::Matx33d){preview=true;});
        window.findChild<QPushButton*>("undistort")->click(); wait(controller);
        check(preview && failures.empty(),"desktop undistort failed");
        check(QDir().mkpath(output),"create output directory");
        controller.requestExport(output+"/calibration.yml",ExportKind::ParametersYaml);
        controller.requestExport(output+"/training-errors.csv",ExportKind::ErrorsCsv);
        auto formal=value(CalibrationSerializer::load(output+"/calibration.yml"));
        check(failures.empty() && formal.result.solution.K==result->solution.K && formal.result.solution.D==result->solution.D,"formal export roundtrip failed");
        auto projectPath=argc==5?args[4]:output+"/normal.camcalib.json";
        check(!QFile::exists(projectPath),"project output already exists");
        check(QDir().mkpath(QFileInfo(projectPath).absolutePath()),"project output directory");
        controller.requestSaveProject(projectPath);check(failures.empty() && !controller.snapshot()->dirty,"project save failed");
        CalibrationController reopened;ResultPtr recovered;
        QObject::connect(&reopened,&ControllerContract::resultReady,[&](TaskContext,ResultPtr r){recovered=r;});
        reopened.requestLoadProject(projectPath);
        check(reopened.snapshot()->canExport && !reopened.snapshot()->dirty && recovered && recovered->solution.K==result->solution.K && recovered->solution.D==result->solution.D,"project restore failed");
        QJsonArray k,d,records; for(double n:result->solution.K.val)k.append(n);for(double n:result->solution.D)d.append(n);
        std::vector<cv::Point3f> board;
        for(int r=0;r<config.innerRows;++r)for(int c=0;c<config.innerCols;++c)board.emplace_back(c*static_cast<float>(config.squareSize),r*static_cast<float>(config.squareSize),0);
        QByteArray csv="file,split,point_count,rms_px\n";
        std::vector<ViewProjection> heldout;
        for(auto split:{"train","validation"}) for(auto item:manifest[split].toArray()) {
            auto name=item.toString(); auto key=name.toStdString(); ViewProjection view; view.imageId=key;view.observed=detections.at(key).corners;
            if(QString(split)=="train") {
                bool found=false;
                for(const auto& v:result->solution.views) {
                    const auto state=controller.snapshot();
                    for(const auto& row:state->images)if(row.record.imageId==v.imageId && QFileInfo(QString::fromUtf8(row.record.pathUtf8.c_str())).fileName()==name) {
                        view=v; view.imageId=key; found=true;
                    }
                }
                check(found,"training view mapping");
            } else {
                check(cv::solvePnP(board,view.observed,result->solution.K,result->solution.D,view.rvec,view.tvecMm),"heldout pose failed");
                cv::projectPoints(board,view.rvec,view.tvecMm,result->solution.K,result->solution.D,view.projected);
                heldout.push_back(view);
            }
            auto error=value(evaluateErrors({view})); double rms=error.overallRmsPx;
            records.append(QJsonObject{{"file",name},{"split",split},{"rms_px",rms},{"rvec",vector(view.rvec)},{"tvec_mm",vector(view.tvecMm)}});
            csv+=name.toUtf8()+","+split+","+QByteArray::number(view.observed.size())+","+QByteArray::number(rms,'g',17)+"\n";
            auto corrected=value(engine->undistort(images.at(key),result->solution,{0.0}));
            cv::Mat left,right,comparison; cv::resize(images.at(key),left,{640,640});cv::resize(corrected.image,right,{640,640});cv::hconcat(left,right,comparison);
            std::vector<uchar> png;cv::imencode(".png",comparison,png);write(output+"/"+name+"-compare.png",QByteArray(reinterpret_cast<const char*>(png.data()),static_cast<int>(png.size())));
        }
        auto validation=value(evaluateErrors(heldout));
        QJsonObject report{{"format","normal-experiment-v1 (not application parameter export)"},{"opencv_version",CV_VERSION},
            {"qt_version",qVersion()},{"manifest",manifest},{"audit",audit},{"K_row_major",k},{"D_k1_k2_p1_p2_k3",d},
            {"opencv_train_rms_px",result->solution.openCvRmsPx},{"independent_train_rms_px",result->errors.overallRmsPx},
            {"heldout_rms_px",validation.overallRmsPx},{"views",records},{"desktop_pipeline_passed",true},{"project_roundtrip_passed",true}};
        write(output+"/report.json",QJsonDocument(report).toJson());write(output+"/errors.csv",csv);write(output+"/manifest.json",manifestBytes);
        std::cout<<QJsonDocument(report).toJson(QJsonDocument::Compact).toStdString()<<'\n';
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
