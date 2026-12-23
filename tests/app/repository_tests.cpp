#include "ProjectRepository.hpp"
#include "CalibrationController.hpp"
#include "ErrorEvaluator.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <opencv2/imgcodecs.hpp>
#include <iostream>
#include <stdexcept>
using namespace camcalib;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
template<class T>T value(Outcome<T> v){if(auto* e=std::get_if<OperationError>(&v))throw std::runtime_error(e->message+e->detail);return std::get<T>(std::move(v));}
QByteArray read(const QString& path){QFile f(path);check(f.open(QIODevice::ReadOnly),"read");return f.readAll();}
void write(const QString& path,const QByteArray& bytes){QFile f(path);check(f.open(QIODevice::WriteOnly),"write");check(f.write(bytes)==bytes.size(),"write bytes");}
QByteArray bitmap(int color){std::vector<uchar> bytes;cv::imencode(".bmp",cv::Mat(480,640,CV_8UC3,cv::Scalar(color,color,color)),bytes);return QByteArray(reinterpret_cast<const char*>(bytes.data()),static_cast<int>(bytes.size()));}
ProjectArchive fixture(const QString& root,LensModel model){
    check(QDir().mkpath(root+"/photos") && QDir().mkpath(root+"/project"),"fixture directories");
    ProjectArchive a;auto& p=a.project;p.inputRevision=7;p.config.squareSize=21.4;p.config.model=model;p.previewImageId="id-2";
    CalibrationResult result;auto& s=result.solution;s.inputRevision=7;s.resultId="cached-result";s.config=p.config;s.imageSize={640,480};s.K={400,0,320,0,410,240,0,0,1};s.D.resize(model==LensModel::Pinhole?5:4);s.openCvRmsPx=0.5;
    for(int i=0;i<4;++i){
        auto id="id-"+std::to_string(i);auto path=root+"/photos/"+QString::number(i)+QString::fromUtf8(" 中文.bmp");auto bytes=bitmap(i);write(path,bytes);
        p.images.push_back({id,path.toUtf8().toStdString(),{640,480},i!=3});
        a.fingerprints[id]={QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()),bytes.size(),QFileInfo(path).lastModified().toMSecsSinceEpoch()};
        DetectionResult detected{id,{640,480},{}};ViewProjection view;view.imageId=id;view.rvec={0,0,0};view.tvecMm={10,20,500};
        for(int r=0;r<6;++r)for(int c=0;c<9;++c)detected.corners.emplace_back(100+c*10.f,100+r*10.f);
        p.detections[id]=detected;view.observed=detected.corners;view.projected=detected.corners;for(auto& point:view.projected)point.x+=0.5f;
        if(i!=3)s.views.push_back(view);
    }
    result.errors=value(evaluateErrors(s.views));p.result=result;return a;
}
void exercise(const QString& root,LensModel model){
    auto a=fixture(root+"/original",model);auto path=root+"/original/project/session.camcalib.json";
    auto saved=value(ProjectRepository::save(path,a));check(saved.issues.empty(),"unchanged save diagnostics");
    auto content=read(path);check(content.contains("../photos/") && !content.contains((root+"/original").toUtf8()),"project leaked absolute paths");
    auto loaded=value(ProjectRepository::load(path));check(loaded.issues.empty() && loaded.project.result && loaded.project.detections.size()==4,"cache restore");
    ProjectModel m;value(m.restore(loaded.project));check(m.snapshot()->canExport && !m.snapshot()->dirty && !m.snapshot()->images[3].record.selected,"restore model/selection");
    check(m.snapshot()->previewImageId=="id-2" && m.snapshot()->inputRevision!=7,"preview/revision rebasing");
    // Entire tree move remains inside this test's explicit temporary directory.
    check(QFileInfo(root+"/original").absoluteFilePath().startsWith(QFileInfo(root).absoluteFilePath()+"/"),"move boundary");
    check(QDir().rename(root+"/original",root+"/moved"),"move fixture tree");path=root+"/moved/project/session.camcalib.json";
    loaded=value(ProjectRepository::load(path));check(loaded.issues.empty() && loaded.project.result,"relative relocation failed");
    auto imagePath=QString::fromUtf8(loaded.project.images[0].pathUtf8.c_str());auto originalBytes=read(imagePath);auto originalTime=QFileInfo(imagePath).lastModified();
    auto replaced=bitmap(12);check(replaced.size()==originalBytes.size(),"same size replacement");write(imagePath,replaced);
    {QFile f(imagePath);check(f.open(QIODevice::ReadWrite) && f.setFileTime(originalTime,QFileDevice::FileModificationTime),"restore modification time");}
    check(QFileInfo(imagePath).size()==originalBytes.size() && QFileInfo(imagePath).lastModified().toMSecsSinceEpoch()==originalTime.toMSecsSinceEpoch(),"replacement metadata not identical");
    auto changed=value(ProjectRepository::load(path));check(!changed.project.result && !changed.project.detections.count("id-0") && changed.project.detections.count("id-1") && changed.project.dirty,"same-metadata hash replacement reused cache");
    check(!changed.issues.empty() && changed.issues[0].code==ErrorCode::InputChanged,"changed diagnosis");
    auto sanitized=value(ProjectRepository::save(root+"/moved/project/changed.json",loaded));check(!sanitized.project.result && !sanitized.project.dirty && !sanitized.issues.empty(),"save blessed old cache after replacement");
    auto sanitizedRead=value(ProjectRepository::load(root+"/moved/project/changed.json"));check(!sanitizedRead.project.result && sanitizedRead.issues.empty() && !sanitizedRead.project.detections.count("id-0"),"sanitized project did not reopen cleanly");
    write(imagePath,originalBytes);
    auto missingPath=QString::fromUtf8(loaded.project.images[1].pathUtf8.c_str());auto missingBytes=read(missingPath);check(QFile::remove(missingPath),"remove fixture image");
    auto missing=value(ProjectRepository::load(path));check(!missing.project.result && missing.project.images.size()==4 && missing.project.images[1].selected && missing.project.detectionErrors.at("id-1").code==ErrorCode::MissingFile,"missing file lost path/selection");
    value(ProjectRepository::save(root+"/moved/project/missing.json",missing));
    write(missingPath,missingBytes);
    auto repaired=value(ProjectRepository::load(root+"/moved/project/missing.json"));
    check(!repaired.project.result && !repaired.project.detectionErrors.count("id-1") && !repaired.project.detections.count("id-1") && repaired.project.dirty && !repaired.issues.empty(),"reappeared image kept stale missing diagnosis or revived invalid cache");
    auto rootJson=QJsonDocument::fromJson(read(path)).object();auto edited=rootJson;auto images=edited["images"].toArray();auto first=images[0].toObject();first["selected"]=false;images[0]=first;edited["images"]=images;
    auto editedPath=root+"/moved/project/edited.json";write(editedPath,QJsonDocument(edited).toJson());auto selected=value(ProjectRepository::load(editedPath));
    check(!selected.project.images[0].selected && selected.project.detections.empty() && !selected.project.result,"edited selection retained cache");
    edited=rootJson;auto config=edited["config"].toObject();config["square_size"]=25.0;edited["config"]=config;write(editedPath,QJsonDocument(edited).toJson());
    auto configured=value(ProjectRepository::load(editedPath));check(configured.project.config.squareSize==25 && configured.project.detections.empty() && !configured.project.result,"edited configuration retained cache");
    edited=rootJson;edited["cache_bundle"]="corrupt";write(editedPath,QJsonDocument(edited).toJson());auto corrupt=value(ProjectRepository::load(editedPath));check(corrupt.project.images.size()==4 && !corrupt.project.result && !corrupt.issues.empty(),"cache corruption lost project");
    edited=rootJson;edited["version"]=99;write(editedPath,QJsonDocument(edited).toJson());auto unsupported=ProjectRepository::load(editedPath);check(std::get<OperationError>(unsupported).code==ErrorCode::UnsupportedVersion,"version handling");
    edited=rootJson;edited.remove("config");write(editedPath,QJsonDocument(edited).toJson());check(std::holds_alternative<OperationError>(ProjectRepository::load(editedPath)),"missing config accepted");
    auto clean=value(ProjectRepository::load(path));auto invalid=clean;invalid.project.config.squareSize=-1;auto preserved=read(path);
    auto originalImage=read(imagePath);check(std::holds_alternative<OperationError>(ProjectRepository::save(imagePath,clean)) && read(imagePath)==originalImage,"project overwrote source image");
    check(std::holds_alternative<OperationError>(ProjectRepository::save(path,invalid)) && read(path)==preserved,"failed save damaged file");
    check(std::holds_alternative<OperationError>(ProjectRepository::save(root+"/absent/file.json",clean)),"bad destination accepted");
    CalibrationController controller;controller.requestLoadProject(path);check(controller.snapshot()->canExport && !controller.snapshot()->dirty,"controller restore");
    auto previous=controller.snapshot();controller.requestLoadProject(editedPath);check(controller.snapshot()->inputRevision==previous->inputRevision && controller.snapshot()->canExport,"bad load replaced live project");
    controller.requestSetSelected("id-3",true);check(controller.snapshot()->dirty && !controller.snapshot()->canExport,"restored result invalidation");
    controller.requestSaveProject(root+"/moved/project/selection.json");check(!controller.snapshot()->dirty,"save did not clear dirty");
    CalibrationController reopened;reopened.requestLoadProject(root+"/moved/project/selection.json");check(reopened.snapshot()->images[3].record.selected && !reopened.snapshot()->canExport,"selection/result state roundtrip");
}
int main(int argc,char** argv){QCoreApplication app(argc,argv);try{QTemporaryDir dir;check(dir.isValid(),"temp dir");exercise(dir.path()+"/normal",LensModel::Pinhole);exercise(dir.path()+"/fish",LensModel::Fisheye);
    ProjectArchive empty;auto path=dir.path()+"/empty.json";value(ProjectRepository::save(path,empty));check(value(ProjectRepository::load(path)).project.images.empty(),"empty config project");
    for(int i=1;i<argc;++i){auto archive=value(ProjectRepository::load(app.arguments()[i]));check(archive.issues.empty() && archive.project.result,"external project cache not reusable");ProjectModel model;value(model.restore(archive.project));check(model.snapshot()->canExport,"external result invalid");}
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}std::cout<<"Project restore, relocation, fingerprints and cache checks passed\n";}
