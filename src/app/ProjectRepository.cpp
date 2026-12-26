// Save and restore project archives, verify image fingerprints and validate cached results.

#include "ProjectRepository.hpp"
#include "CalibrationSerializer.hpp"
#include <QFile>
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QCryptographicHash>
#include <opencv2/imgcodecs.hpp>
#include <cmath>
#include <limits>
#include <set>
#include <algorithm>
#include <stdexcept>

namespace camcalib {
namespace {
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
QString text(const QJsonValue& v){require(v.isString(),"missing/string field invalid");return v.toString();}
double number(const QJsonValue& v){require(v.isDouble() && std::isfinite(v.toDouble()),"invalid numeric field");return v.toDouble();}
int integer(const QJsonValue& v){auto n=number(v);require(n>=0 && n<=std::numeric_limits<int>::max() && n==std::floor(n),"invalid integer");return static_cast<int>(n);}
Revision revision(const QJsonValue& v){auto s=text(v);require(!s.isEmpty(),"empty revision");for(auto c:s)require(c>='0' && c<='9',"invalid revision");bool ok=false;auto n=s.toULongLong(&ok);require(ok,"revision overflow");return n;}
qint64 signedNumber(const QJsonValue& v){bool ok=false;auto n=text(v).toLongLong(&ok);require(ok,"invalid file metadata");return n;}
QString hash(const QByteArray& b){return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex());}
bool absolute(const QString& path){return QDir::isAbsolutePath(path) || (path.size()>2 && path[1]==':');}
OperationError invalid(const std::string& detail){return {ErrorCode::InvalidResult,"项目文件无效",{},detail};}
void issue(ProjectArchive& a,ErrorCode code,const char* message,std::optional<ImageId> id={},const std::string& detail={}){a.issues.push_back({code,message,id,detail});}
QJsonObject configJson(const CalibrationConfig& c){return {{"high_distortion",c.highDistortion},{"pattern",int(c.pattern)},{"radial_coefficients",c.solver.radialCoefficients},{"tangential_distortion",c.solver.tangentialDistortion},{"model",static_cast<int>(c.model)},{"inner_cols",c.innerCols},{"inner_rows",c.innerRows},{"square_size",c.squareSize},{"unit",static_cast<int>(c.unit)},{"max_iterations",c.solver.maxIterations},{"epsilon",c.solver.epsilon}};}
CalibrationConfig parseConfig(const QJsonObject& o){CalibrationConfig c;c.highDistortion=o["high_distortion"].toBool(false);c.pattern=static_cast<PatternType>(o["pattern"].toInt(0));c.solver.radialCoefficients=o["radial_coefficients"].toInt(3);c.solver.tangentialDistortion=o["tangential_distortion"].toBool(true);c.model=static_cast<LensModel>(integer(o["model"]));c.innerCols=integer(o["inner_cols"]);c.innerRows=integer(o["inner_rows"]);c.squareSize=number(o["square_size"]);c.unit=static_cast<LengthUnit>(integer(o["unit"]));c.solver.maxIterations=integer(o["max_iterations"]);c.solver.epsilon=number(o["epsilon"]);return c;}
QJsonObject inputs(const QJsonObject& root){return {{"config",root["config"]},{"images",root["images"]},{"input_revision",root["input_revision"]}};}
void clearCaches(ProjectState& p){p.detections.clear();p.detectionErrors.clear();p.result.reset();for(auto& image:p.images)image.detectionState=DetectionState::NotRun;}
struct Probe {FileFingerprint fingerprint;cv::Size imageSize;};
Outcome<Probe> probe(const ImageRecord& image){
    auto path=QString::fromUtf8(image.pathUtf8.c_str());
    if(absolute(path) && !QDir::isAbsolutePath(path))return OperationError{ErrorCode::MissingFile,"当前系统无法解析图片绝对路径",image.imageId,image.pathUtf8};
    QFile file(path);QFileInfo before(path);
    if(!before.isFile())return OperationError{ErrorCode::MissingFile,"图片文件缺失，路径与选择已保留",image.imageId,image.pathUtf8};
    if(!file.open(QIODevice::ReadOnly))return OperationError{ErrorCode::ImageReadFailed,"图片无法读取",image.imageId,file.errorString().toStdString()};
    const auto beforeSize=before.size();const auto beforeTime=before.lastModified();
    auto bytes=file.readAll();QFileInfo after(path);
    if(file.error()!=QFileDevice::NoError)return OperationError{ErrorCode::ImageReadFailed,"读取图片失败",image.imageId,file.errorString().toStdString()};
    if(beforeSize!=after.size() || beforeTime!=after.lastModified() || after.size()!=bytes.size())
        return OperationError{ErrorCode::InputChanged,"读取期间图片发生变化，请稍后重试",image.imageId,image.pathUtf8};
    try {
        std::vector<uchar> buffer(bytes.begin(),bytes.end());auto pixels=cv::imdecode(buffer,cv::IMREAD_COLOR);
        if(pixels.empty())return OperationError{ErrorCode::ImageReadFailed,"图片内容无法解码",image.imageId,image.pathUtf8};
        return Probe{{hash(bytes),after.size(),after.lastModified().toMSecsSinceEpoch()},pixels.size()};
    }catch(const std::exception& e){return OperationError{ErrorCode::ImageReadFailed,"图片解码失败",image.imageId,e.what()};}
}
void verifyInputs(ProjectArchive& a){
    bool changed=false;
    for(auto& image:a.project.images){
        auto answer=probe(image);
        if(auto* error=std::get_if<OperationError>(&answer)){
            a.issues.push_back(*error);a.project.detections.erase(image.imageId);a.project.detectionErrors[image.imageId]=*error;
            image.detectionState=DetectionState::Failed;changed=true;continue;
        }
        auto current=std::get<Probe>(answer);auto& previous=a.fingerprints[image.imageId];
        bool hasCache=a.project.detections.count(image.imageId) || a.project.result.has_value();
        bool different=(!previous.sha256.isEmpty() && previous.sha256!=current.fingerprint.sha256) ||
            (previous.sha256.isEmpty() && hasCache) || image.imageSize!=current.imageSize;
        previous=current.fingerprint;
        if(different){
            OperationError error{ErrorCode::InputChanged,"图片内容已变化，缓存已失效，请重新检测",image.imageId,image.pathUtf8};
            a.issues.push_back(error);a.project.detections.erase(image.imageId);a.project.detectionErrors[image.imageId]=error;
            image.imageSize=current.imageSize;image.detectionState=DetectionState::Failed;changed=true;
        } else if(!a.project.detections.count(image.imageId)) {
            auto old=a.project.detectionErrors.find(image.imageId);
            if(old!=a.project.detectionErrors.end() && (old->second.code==ErrorCode::MissingFile || old->second.code==ErrorCode::ImageReadFailed)) {
                a.project.detectionErrors.erase(old);image.detectionState=DetectionState::NotRun;changed=true;
                issue(a,ErrorCode::InputChanged,"图片已恢复可读取，请重新检测",image.imageId,image.pathUtf8);
            }
        }
    }
    if(changed){
        require(a.project.inputRevision<std::numeric_limits<Revision>::max(),"revision overflow");
        ++a.project.inputRevision;a.project.result.reset();a.project.dirty=true;
    }
}
void validateBasic(const ProjectState& p){auto basic=p;clearCaches(basic);ProjectModel validator;auto answer=validator.restore(basic);if(auto* e=std::get_if<OperationError>(&answer))throw std::runtime_error(e->message);}
void checkCaches(ProjectArchive& a){ProjectModel validator;auto answer=validator.restore(a.project);if(auto* e=std::get_if<OperationError>(&answer)){clearCaches(a.project);a.project.dirty=true;issue(a,ErrorCode::InvalidResult,"项目缓存与配置不一致，已清除，请重新检测",{},e->message);}}
QByteArray encode(const QString& path,const ProjectArchive& a){
    QDir base(QFileInfo(path).absolutePath());QJsonArray images,detections,errors;
    std::map<ImageId,std::string> storedPaths;
    for(const auto& image:a.project.images){
        auto original=QString::fromUtf8(image.pathUtf8.c_str());
        auto stored=(absolute(original) && !QDir::isAbsolutePath(original))?original:base.relativeFilePath(original);
        stored=QDir::cleanPath(stored);storedPaths[image.imageId]=stored.toUtf8().toStdString();
        auto it=a.fingerprints.find(image.imageId);auto f=it==a.fingerprints.end()?FileFingerprint{}:it->second;
        images.append(QJsonObject{{"id",QString::fromStdString(image.imageId)},{"path",stored},{"path_type",absolute(stored)?"absolute":"relative"},
            {"width",image.imageSize.width},{"height",image.imageSize.height},{"selected",image.selected},
            {"fingerprint",QJsonObject{{"sha256",f.sha256},{"size",QString::number(f.size)},{"modified_ms",QString::number(f.modifiedMs)}}}});
        auto d=a.project.detections.find(image.imageId);
        if(d!=a.project.detections.end()){QJsonArray points;for(auto p:d->second.corners)points.append(QJsonArray{p.x,p.y});detections.append(QJsonObject{{"id",QString::fromStdString(image.imageId)},{"points",points}});}
        auto e=a.project.detectionErrors.find(image.imageId);
        if(e!=a.project.detectionErrors.end())errors.append(QJsonObject{{"id",QString::fromStdString(image.imageId)},{"code",static_cast<int>(e->second.code)},{"message",QString::fromStdString(e->second.message)},{"detail",QString::fromStdString(e->second.detail)}});
    }
    QJsonObject root{{"format","camcalib-project"},{"version",1},{"config",configJson(a.project.config)},{"images",images},{"input_revision",QString::number(a.project.inputRevision)},
        {"preview_image_id",a.project.previewImageId?QString::fromStdString(*a.project.previewImageId):QString()}};
    QString yaml;
    if(a.project.result){
        CalibrationDocument document;document.result=*a.project.result;
        for(const auto& view:document.result.solution.views)document.imagePathsUtf8.emplace(view.imageId,storedPaths.at(view.imageId));
        auto bytes=CalibrationSerializer::encode(document);if(auto* e=std::get_if<OperationError>(&bytes))throw std::runtime_error(e->message+e->detail);
        yaml=QString::fromUtf8(std::get<QByteArray>(bytes));
    }
    // Preserve exact bundle bytes across Qt versions; compare parsed input bindings on load.
    auto bundle=QJsonDocument(QJsonObject{{"inputs",inputs(root)},{"detections",detections},{"errors",errors},{"calibration_yaml",yaml}}).toJson(QJsonDocument::Compact);
    root["cache_bundle"]=QString::fromUtf8(bundle);root["cache_sha256"]=hash(bundle);
    return QJsonDocument(root).toJson();
}
}
Outcome<ProjectArchive> ProjectRepository::save(const QString& path,ProjectArchive a){
    try {
        validateBasic(a.project);
        const auto target=QFileInfo(path);const auto targetAbsolute=target.absoluteFilePath();const auto targetCanonical=target.canonicalFilePath();
        for(const auto& image:a.project.images){
            QFileInfo source(QString::fromUtf8(image.pathUtf8.c_str()));
#ifdef _WIN32
            constexpr auto sensitivity=Qt::CaseInsensitive;
#else
            constexpr auto sensitivity=Qt::CaseSensitive;
#endif
            if(targetAbsolute.compare(source.absoluteFilePath(),sensitivity)==0 || (!targetCanonical.isEmpty() && targetCanonical.compare(source.canonicalFilePath(),sensitivity)==0))
                return OperationError{ErrorCode::InvalidConfig,"项目文件不能覆盖原始图片",image.imageId,image.pathUtf8};
        }
        verifyInputs(a);checkCaches(a);
        auto bytes=encode(path,a);require(bytes.size()<=128*1024*1024,"project exceeds 128 MiB");QSaveFile file(path);file.setDirectWriteFallback(false);
        if(path.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            return OperationError{ErrorCode::IoFailed,"项目保存失败，原文件保持不变",{},file.errorString().toStdString()};
        a.project.dirty=false;return a;
    }catch(const std::exception& e){return invalid(e.what());}
}
Outcome<ProjectArchive> ProjectRepository::load(const QString& path){
    QFile file(path);if(!file.open(QIODevice::ReadOnly))return OperationError{ErrorCode::IoFailed,"无法打开项目文件",{},file.errorString().toStdString()};
    if(file.size()>128*1024*1024)return invalid("project exceeds 128 MiB");
    auto bytes=file.readAll();if(file.error()!=QFileDevice::NoError)return OperationError{ErrorCode::IoFailed,"项目读取失败",{},file.errorString().toStdString()};
    try {
        QJsonParseError parse;auto document=QJsonDocument::fromJson(bytes,&parse);require(parse.error==QJsonParseError::NoError && document.isObject(),"invalid JSON");auto root=document.object();
        require(text(root["format"])=="camcalib-project","invalid project format");
        if(integer(root["version"])!=1)return OperationError{ErrorCode::UnsupportedVersion,"不支持的项目文件版本",{}, {}};
        ProjectArchive a;require(root["config"].isObject() && root["images"].isArray(),"missing configuration/images");
        a.project.config=parseConfig(root["config"].toObject());a.project.inputRevision=revision(root["input_revision"]);
        auto preview=text(root["preview_image_id"]);if(!preview.isEmpty())a.project.previewImageId=preview.toStdString();
        QDir base(QFileInfo(path).absolutePath());std::map<ImageId,ImageRecord> records;std::map<ImageId,QString> storedPaths;
        for(const auto& value:root["images"].toArray()){
            require(value.isObject(),"invalid image entry");auto o=value.toObject();auto id=text(o["id"]).toStdString();auto stored=text(o["path"]);auto type=text(o["path_type"]);
            require(!id.empty() && !stored.isEmpty() && (type=="relative" || type=="absolute"),"invalid path/ID");
            require((type=="relative" && !absolute(stored)) || (type=="absolute" && absolute(stored)),"path type mismatch");
            auto resolved=type=="relative"?base.absoluteFilePath(stored):stored;require(o["selected"].isBool(),"invalid selection");
            ImageRecord record{id,QDir::cleanPath(resolved).toUtf8().toStdString(),{integer(o["width"]),integer(o["height"])},o["selected"].toBool()};
            require(records.emplace(id,record).second,"duplicate image ID");storedPaths.emplace(id,stored);a.project.images.push_back(record);
            require(o["fingerprint"].isObject(),"missing fingerprint");auto f=o["fingerprint"].toObject();auto sha=text(f["sha256"]);
            require(sha.isEmpty() || (sha.size()==64 && std::all_of(sha.begin(),sha.end(),[](QChar c){return (c>='0'&&c<='9') || (c>='a'&&c<='f');})),"invalid SHA-256");
            a.fingerprints.emplace(id,FileFingerprint{sha,signedNumber(f["size"]),signedNumber(f["modified_ms"])});
        }
        validateBasic(a.project);
        try {
            auto bundle=text(root["cache_bundle"]).toUtf8();require(hash(bundle)==text(root["cache_sha256"]),"cache checksum mismatch");
            auto cached=QJsonDocument::fromJson(bundle);require(cached.isObject(),"invalid cache bundle");auto cache=cached.object();
            require(cache["inputs"].isObject() && cache["inputs"].toObject()==inputs(root),"input/configuration binding mismatch");
            require(cache["detections"].isArray() && cache["errors"].isArray(),"invalid cache arrays");
            for(const auto& value:cache["detections"].toArray()){
                auto o=value.toObject();auto id=text(o["id"]).toStdString();require(records.count(id) && o["points"].isArray(),"unknown detection ID/points");
                DetectionResult detection{id,records.at(id).imageSize,{}};
                for(const auto& point:o["points"].toArray()){require(point.isArray() && point.toArray().size()==2,"invalid point");auto p=point.toArray();detection.corners.emplace_back(static_cast<float>(number(p[0])),static_cast<float>(number(p[1])));}
                require(a.project.detections.emplace(id,std::move(detection)).second,"duplicate detection ID");
            }
            for(const auto& value:cache["errors"].toArray()){
                auto o=value.toObject();auto id=text(o["id"]).toStdString();int code=integer(o["code"]);require(records.count(id) && code<=static_cast<int>(ErrorCode::InputChanged),"invalid error cache");
                require(a.project.detectionErrors.emplace(id,OperationError{static_cast<ErrorCode>(code),text(o["message"]).toStdString(),id,text(o["detail"]).toStdString()}).second,"duplicate error cache");
            }
            auto yaml=text(cache["calibration_yaml"]);
            if(!yaml.isEmpty()){
                auto decoded=CalibrationSerializer::decode(yaml.toUtf8());if(auto* e=std::get_if<OperationError>(&decoded))throw std::runtime_error(e->message+e->detail);
                auto result=std::get<CalibrationDocument>(decoded);
                for(const auto& entry:result.imagePathsUtf8)require(records.count(entry.first) && QString::fromUtf8(entry.second.c_str())==storedPaths.at(entry.first),"result path mapping mismatch");
                a.project.result=std::move(result.result);
            }
        }catch(const std::exception& e){clearCaches(a.project);a.project.dirty=true;issue(a,ErrorCode::InvalidResult,"项目缓存校验失败，配置和选择已保留，请重新检测",{},e.what());}
        checkCaches(a);verifyInputs(a);return a;
    }catch(const std::exception& e){return invalid(e.what());}
}
}
