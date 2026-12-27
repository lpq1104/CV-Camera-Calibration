// Validate calibration results and read or export parameter and error-report files.

#include "CalibrationSerializer.hpp"
#include "ErrorEvaluator.hpp"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>
#include <QLocale>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace camcalib {
namespace {
constexpr auto definition = "sqrt(sum(dx^2+dy^2)/point_count); px";
void require(bool v, const char* message) { if (!v) throw std::runtime_error(message); }
bool finite(double n) { return std::isfinite(n); }
bool close(double a, double b) { return std::abs(a-b) <= 1e-6*(1+std::abs(b)); }
OperationError invalid(const std::string& detail) { return {ErrorCode::InvalidResult,"标定文件内容无效",{},detail}; }
Outcome<Success> commit(const QString& path, const QByteArray& bytes) {
    if (path.isEmpty()) return OperationError{ErrorCode::IoFailed,"保存路径为空",{}, {}};
    QSaveFile file(path); file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        return OperationError{ErrorCode::IoFailed,"文件保存失败，原文件保持不变",{},file.errorString().toStdString()};
    return Success{};
}
std::string string(const cv::FileNode& node) { require(node.isString(),"missing/string field invalid"); return static_cast<std::string>(node); }
double number(const cv::FileNode& node) { require(node.isReal() || node.isInt(),"missing/numeric field invalid"); double n=static_cast<double>(node); require(finite(n),"non-finite numeric field"); return n; }
int integer(const cv::FileNode& node) { double n=number(node); require(n>=0 && n<=std::numeric_limits<int>::max() && n==std::floor(n),"invalid integer field"); return static_cast<int>(n); }
cv::Mat matrix(const cv::FileNode& node, int rows, int cols, int type) {
    require(node.isMap(),"missing matrix"); cv::Mat m; node>>m;
    require(m.rows==rows && m.cols==cols && m.type()==type && cv::checkRange(m),"invalid matrix type/shape/value"); return m;
}
std::uint64_t revision(const cv::FileNode& node) {
    auto s=string(node); require(!s.empty() && s.find_first_not_of("0123456789")==std::string::npos,"invalid revision");
    std::size_t used=0; auto n=std::stoull(s,&used); require(used==s.size(),"invalid revision"); return n;
}
QString quote(const QString& text) { auto s=text; s.replace('"',"\"\""); return '"'+s+'"'; }
}
Outcome<Success> CalibrationSerializer::validate(const CalibrationDocument& doc) {
    try {
        const auto& s=doc.result.solution; const auto& c=s.config;
        require(!s.resultId.empty(),"resultId required");
        require(c.model==LensModel::Pinhole || c.model==LensModel::Fisheye,"unsupported model");
        require(c.unit==LengthUnit::Millimeter || c.unit==LengthUnit::Centimeter || c.unit==LengthUnit::Meter,"invalid unit");
        require(c.pattern==PatternType::Checkerboard || c.pattern==PatternType::AsymmetricCircles || c.pattern==PatternType::SymmetricCircles,"invalid pattern");
        require(c.solver.radialCoefficients==2 || c.solver.radialCoefficients==3,"invalid radial coefficients");
        require(c.innerCols>=3 && c.innerRows>=3 && static_cast<long long>(c.innerCols)*c.innerRows<=10000000,"invalid board");
        require(finite(c.squareSize) && c.squareSize>0 && c.solver.maxIterations>0 && finite(c.solver.epsilon) && c.solver.epsilon>0,"invalid configuration");
        const double mm=c.squareSize*(c.unit==LengthUnit::Meter?1000:c.unit==LengthUnit::Centimeter?10:1);
        require(finite(mm) && mm>0 && finite(mm*std::max(c.innerCols,c.innerRows)),"invalid mm scale");
        require(s.imageSize.width>0 && s.imageSize.height>0,"invalid image size");
        for(double x:s.K.val) require(finite(x),"non-finite K");
        require(s.K(0,0)>0 && s.K(1,1)>0 && s.K(0,1)==0 && s.K(1,0)==0 && s.K(2,0)==0 && s.K(2,1)==0 && s.K(2,2)==1,"invalid K");
        require(s.D.size()==(c.model==LensModel::Pinhole?5u:4u),"D length/model mismatch"); for(double x:s.D)require(finite(x),"non-finite D");
        require(finite(s.openCvRmsPx) && s.openCvRmsPx>=0 && s.views.size()>=2,"invalid RMS/views");
        std::set<ImageId> ids;
        for(const auto& v:s.views) {
            require(ids.insert(v.imageId).second && !v.imageId.empty(),"duplicate/missing image ID");
            require(v.observed.size()==static_cast<std::size_t>(c.innerCols)*c.innerRows,"board/point count mismatch");
            for(auto p:v.observed)require(finite(p.x) && finite(p.y) && p.x>=0 && p.y>=0 && p.x<s.imageSize.width && p.y<s.imageSize.height,"observation outside image");
            for(int i=0;i<3;++i)require(finite(v.rvec[i]) && finite(v.tvecMm[i]),"invalid pose");
            auto path=doc.imagePathsUtf8.find(v.imageId); require(path!=doc.imagePathsUtf8.end() && !path->second.empty(),"missing image path mapping");
        }
        require(doc.imagePathsUtf8.size()==ids.size(),"extra path mapping");
        auto evaluated=evaluateErrors(s.views); require(std::holds_alternative<ErrorSummary>(evaluated),"invalid projection points");
        const auto& expected=std::get<ErrorSummary>(evaluated); const auto& actual=doc.result.errors;
        require(finite(actual.overallRmsPx) && actual.overallRmsPx>=0 && close(actual.overallRmsPx,expected.overallRmsPx) && actual.perView.size()==ids.size(),"overall RMS mismatch");
        for(const auto& e:actual.perView) {
            require(ids.erase(e.imageId)==1 && finite(e.rmsPx) && e.rmsPx>=0,"invalid/duplicate error ID");
            for(const auto& x:expected.perView)if(x.imageId==e.imageId) require(e.pointCount==x.pointCount && close(e.rmsPx,x.rmsPx),"per-view RMS mismatch");
        }
        return Success{};
    } catch(const std::exception& e) { return invalid(e.what()); }
}
Outcome<QByteArray> CalibrationSerializer::encode(const CalibrationDocument& doc) {
    auto valid=validate(doc); if(auto* error=std::get_if<OperationError>(&valid))return *error;
    try {
        const auto& s=doc.result.solution;const auto& c=s.config;
        cv::FileStorage f("parameters.yml",cv::FileStorage::WRITE|cv::FileStorage::MEMORY|cv::FileStorage::FORMAT_YAML);
        f<<"format"<<"camcalib-parameters"<<"version"<<1<<"result_id"<<s.resultId<<"input_revision"<<std::to_string(s.inputRevision)
         <<"model"<<(c.model==LensModel::Pinhole?"pinhole":"fisheye")<<"image_width"<<s.imageSize.width<<"image_height"<<s.imageSize.height
         <<"board_cols"<<c.innerCols<<"board_rows"<<c.innerRows<<"square_size"<<c.squareSize<<"display_unit"<<(c.unit==LengthUnit::Millimeter?"mm":c.unit==LengthUnit::Centimeter?"cm":"m")
         <<"translation_unit"<<"mm"<<"pose_convention"<<"board_to_camera"<<"max_iterations"<<c.solver.maxIterations<<"epsilon"<<c.solver.epsilon
         <<"high_distortion"<<int(c.highDistortion)<<"pattern_type"<<int(c.pattern)<<"radial_coefficients"<<c.solver.radialCoefficients<<"tangential_distortion"<<int(c.solver.tangentialDistortion)
         <<"K"<<cv::Mat(s.K)<<"D"<<cv::Mat(s.D,true)<<"error_definition"<<definition<<"opencv_rms_px"<<s.openCvRmsPx<<"overall_rms_px"<<doc.result.errors.overallRmsPx<<"views"<<"[";
        for(const auto& v:s.views) {
            const ViewError* error=nullptr;for(const auto& e:doc.result.errors.perView)if(e.imageId==v.imageId)error=&e;
            f<<"{"<<"image_id"<<v.imageId<<"path_utf8"<<doc.imagePathsUtf8.at(v.imageId)<<"rvec_rad"<<cv::Mat(v.rvec)<<"tvec_mm"<<cv::Mat(v.tvecMm)
             <<"observed_px"<<cv::Mat(v.observed).reshape(1)<<"projected_px"<<cv::Mat(v.projected).reshape(1)
             <<"point_count"<<static_cast<int>(error->pointCount)<<"rms_px"<<error->rmsPx<<"}";
        }
        f<<"]"; return QByteArray::fromStdString(f.releaseAndGetString());
    } catch(const std::exception& e){return invalid(e.what());}
}
Outcome<Success> CalibrationSerializer::save(const QString& path, const CalibrationDocument& doc) {
    auto bytes=encode(doc);if(auto* error=std::get_if<OperationError>(&bytes))return *error;
    return commit(path,std::get<QByteArray>(bytes));
}
Outcome<CalibrationDocument> CalibrationSerializer::load(const QString& path) {
    QFile file(path);if(!file.open(QIODevice::ReadOnly))return OperationError{ErrorCode::IoFailed,"无法读取参数文件",{},file.errorString().toStdString()};
    if(file.size()>64*1024*1024)return invalid("parameter file exceeds 64 MiB");
    auto bytes=file.readAll();if(file.error()!=QFileDevice::NoError)return OperationError{ErrorCode::IoFailed,"读取参数文件失败",{},file.errorString().toStdString()};
    return decode(bytes);
}
Outcome<CalibrationDocument> CalibrationSerializer::decode(const QByteArray& bytes) {
    if(bytes.size()>64*1024*1024)return invalid("parameter data exceeds 64 MiB");
    try {
        cv::FileStorage f(bytes.toStdString(),cv::FileStorage::READ|cv::FileStorage::MEMORY|cv::FileStorage::FORMAT_YAML);
        require(f.isOpened(),"invalid YAML");require(string(f["format"])=="camcalib-parameters","invalid format");
        if(integer(f["version"])!=1)return OperationError{ErrorCode::UnsupportedVersion,"不支持的标定参数版本",{}, {}};
        CalibrationDocument doc;auto& s=doc.result.solution;auto& c=s.config;
        s.resultId=string(f["result_id"]);s.inputRevision=revision(f["input_revision"]);
        auto model=string(f["model"]);require(model=="pinhole" || model=="fisheye","unsupported model");c.model=model=="pinhole"?LensModel::Pinhole:LensModel::Fisheye;
        s.imageSize={integer(f["image_width"]),integer(f["image_height"])};
        c.innerCols=integer(f["board_cols"]);c.innerRows=integer(f["board_rows"]);c.squareSize=number(f["square_size"]);
        auto unit=string(f["display_unit"]);require(unit=="mm" || unit=="cm" || unit=="m","invalid unit");c.unit=unit=="mm"?LengthUnit::Millimeter:unit=="cm"?LengthUnit::Centimeter:LengthUnit::Meter;
        require(string(f["translation_unit"])=="mm" && string(f["pose_convention"])=="board_to_camera" && string(f["error_definition"])==definition,"unsupported conventions");
        if(!f["high_distortion"].empty()) c.highDistortion=integer(f["high_distortion"])!=0;
        if(!f["pattern_type"].empty()) c.pattern=static_cast<PatternType>(integer(f["pattern_type"]));
        if(!f["radial_coefficients"].empty()) c.solver.radialCoefficients=integer(f["radial_coefficients"]);
        if(!f["tangential_distortion"].empty()) c.solver.tangentialDistortion=integer(f["tangential_distortion"])!=0;
        c.solver.maxIterations=integer(f["max_iterations"]);c.solver.epsilon=number(f["epsilon"]);
        s.K=cv::Matx33d(matrix(f["K"],3,3,CV_64F));auto dist=matrix(f["D"],c.model==LensModel::Pinhole?5:4,1,CV_64F);
        s.D.assign(dist.ptr<double>(),dist.ptr<double>()+dist.total());s.openCvRmsPx=number(f["opencv_rms_px"]);doc.result.errors.overallRmsPx=number(f["overall_rms_px"]);
        auto views=f["views"];require(views.isSeq(),"missing view sequence");
        for(const auto& n:views) {
            ViewProjection v;v.imageId=string(n["image_id"]);require(doc.imagePathsUtf8.emplace(v.imageId,string(n["path_utf8"])).second,"duplicate ID");
            v.rvec=cv::Vec3d(matrix(n["rvec_rad"],3,1,CV_64F));v.tvecMm=cv::Vec3d(matrix(n["tvec_mm"],3,1,CV_64F));
            int count=integer(n["point_count"]);require(count>0 && count<=10000000,"invalid point count");
            auto observed=matrix(n["observed_px"],count,2,CV_32F),projected=matrix(n["projected_px"],count,2,CV_32F);
            for(int i=0;i<count;++i){v.observed.emplace_back(observed.at<float>(i,0),observed.at<float>(i,1));v.projected.emplace_back(projected.at<float>(i,0),projected.at<float>(i,1));}
            doc.result.errors.perView.push_back({v.imageId,static_cast<std::uint64_t>(count),number(n["rms_px"])});s.views.push_back(std::move(v));
        }
        auto valid=validate(doc);if(auto* e=std::get_if<OperationError>(&valid))return *e;return doc;
    }catch(const std::exception& e){return invalid(e.what());}
}
Outcome<Success> CalibrationSerializer::exportCsv(const QString& path,const CalibrationDocument& doc) {
    auto valid=validate(doc);if(std::holds_alternative<OperationError>(valid))return valid;
    QString text;QTextStream out(&text);out.setLocale(QLocale::c());out.setRealNumberPrecision(17);
    out<<"image_id,file_name,path_utf8,model,point_count,rms_px\r\n";
    for(const auto& e:doc.result.errors.perView) {
        auto source=QString::fromUtf8(doc.imagePathsUtf8.at(e.imageId).c_str());auto normalized=source;normalized.replace('\\','/');
        out<<quote(QString::fromUtf8(e.imageId.c_str()))<<','<<quote(QFileInfo(normalized).fileName())<<','<<quote(source)<<','
           <<(doc.result.solution.config.model==LensModel::Pinhole?"pinhole":"fisheye")<<','<<e.pointCount<<','<<e.rmsPx<<"\r\n";
    }
    out.flush();return commit(path,text.toUtf8());
}
}
