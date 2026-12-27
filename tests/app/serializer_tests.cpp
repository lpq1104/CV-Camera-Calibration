#include "CalibrationSerializer.hpp"
#include "ErrorEvaluator.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <limits>
#include <stdexcept>
#include <iostream>
using namespace camcalib;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
template<class T>T value(Outcome<T> v){if(auto* e=std::get_if<OperationError>(&v))throw std::runtime_error(e->message+e->detail);return std::get<T>(v);}
QByteArray bytes(const QString& p){QFile f(p);check(f.open(QIODevice::ReadOnly),"read fixture");return f.readAll();}
void write(const QString& p,const QByteArray& b){QFile f(p);check(f.open(QIODevice::WriteOnly),"write fixture");check(f.write(b)==b.size(),"fixture write");}
CalibrationDocument fixture(LensModel model){
    CalibrationDocument d;auto& s=d.result.solution;s.resultId="result-1";s.inputRevision=std::numeric_limits<Revision>::max();
    s.config.model=model;s.config.squareSize=2.14;s.config.unit=LengthUnit::Centimeter;s.imageSize={640,480};
    s.K={400,0,320,0,410,240,0,0,1};s.D.resize(model==LensModel::Pinhole?5:4);s.openCvRmsPx=0.5;
    for(int i=0;i<2;++i){ViewProjection v;v.imageId="id-"+std::to_string(i);v.rvec={0.1,0.2,0.3};v.tvecMm={10,20,500};
        for(int r=0;r<6;++r)for(int c=0;c<9;++c){v.observed.emplace_back(100+c*12.f,100+r*12.f);v.projected.emplace_back(100.5f+c*12.f,100+r*12.f);}
        s.views.push_back(v);d.imagePathsUtf8[v.imageId]="/测试 路径/图,\""+std::to_string(i)+".png";
    }
    d.result.errors=value(evaluateErrors(s.views));return d;
}
int main(int argc,char** argv){QCoreApplication app(argc,argv);try{
    QTemporaryDir dir;check(dir.isValid(),"temp directory");auto path=dir.path()+QString::fromUtf8("/参数 中文.yml");auto bad=dir.path()+"/bad.yml";
    for(auto model:{LensModel::Pinhole,LensModel::Fisheye}){
        auto original=fixture(model);
        original.result.solution.config.pattern=PatternType::AsymmetricCircles;
        original.result.solution.config.highDistortion=true;
        original.result.solution.config.solver.radialCoefficients=2;
        original.result.solution.config.solver.tangentialDistortion=false;
        value(CalibrationSerializer::save(path,original));auto loaded=value(CalibrationSerializer::load(path));
        check(loaded.result.solution.config.highDistortion,"detection level lost on roundtrip");
        check(loaded.result.solution.config.pattern==PatternType::AsymmetricCircles && loaded.result.solution.config.solver.radialCoefficients==2 && !loaded.result.solution.config.solver.tangentialDistortion,"pattern/options lost on roundtrip");
        check(loaded.result.solution.K==original.result.solution.K && loaded.result.solution.D==original.result.solution.D,"matrix roundtrip");
        check(loaded.result.solution.views.size()==2,"two-view roundtrip lost views");
        check(loaded.result.solution.inputRevision==std::numeric_limits<Revision>::max(),"revision precision loss");
        check(loaded.result.solution.config.unit==LengthUnit::Centimeter && loaded.result.solution.config.squareSize==2.14,"units lost");
        check(loaded.imagePathsUtf8==original.imagePathsUtf8 && loaded.result.solution.views[0].observed==original.result.solution.views[0].observed,"paths/points lost");
        auto csv=dir.path()+"/errors.csv";value(CalibrationSerializer::exportCsv(csv,loaded));
        check(bytes(csv).contains("\"图,\"\"0.png\"") && bytes(csv).contains(",54,0.5\r\n"),"CSV escaping or RMS");
        auto preserved=bytes(path);auto invalid=original;invalid.result.solution.K(0,0)=std::numeric_limits<double>::quiet_NaN();
        check(std::holds_alternative<OperationError>(CalibrationSerializer::save(path,invalid)) && bytes(path)==preserved,"invalid save damaged old file");
        check(std::holds_alternative<OperationError>(CalibrationSerializer::save(dir.path()+"/missing/file.yml",original)),"unwritable destination accepted");
        auto text=preserved;text.replace("version: 1","version: 99");write(bad,text);
        auto unsupported=CalibrationSerializer::load(bad);check(std::get<OperationError>(unsupported).code==ErrorCode::UnsupportedVersion,"version error");
        text=preserved;text.replace("K:","removed_K:");write(bad,text);check(std::holds_alternative<OperationError>(CalibrationSerializer::load(bad)),"missing K accepted");
        text=preserved;
        if(model==LensModel::Pinhole)text.replace("model: pinhole","model: fisheye");else text.replace("model: fisheye","model: pinhole");
        write(bad,text);check(std::holds_alternative<OperationError>(CalibrationSerializer::load(bad)),"model/D mismatch accepted");
        text=preserved;text.replace("rows: 3","rows: 2");write(bad,text);check(std::holds_alternative<OperationError>(CalibrationSerializer::load(bad)),"bad matrix shape accepted");
        text=preserved;int first=text.indexOf("opencv_rms_px:");int last=text.indexOf('\n',first);
        check(first>=0 && last>first,"find RMS field");text.replace(first,last-first,"opencv_rms_px: .Nan");write(bad,text);
        check(std::holds_alternative<OperationError>(CalibrationSerializer::load(bad)),"NaN read accepted");
        invalid=original;invalid.result.errors.overallRmsPx=9;check(std::holds_alternative<OperationError>(CalibrationSerializer::exportCsv(csv,invalid)),"incorrect statistics accepted");
        invalid=original;invalid.result.solution.views[1].imageId="id-0";check(std::holds_alternative<OperationError>(CalibrationSerializer::validate(invalid)),"duplicate image accepted");
        invalid=original;invalid.result.solution.views.resize(1);
        invalid.imagePathsUtf8.erase("id-1");invalid.result.errors=value(evaluateErrors(invalid.result.solution.views));
        check(std::holds_alternative<OperationError>(CalibrationSerializer::validate(invalid)),"single-view result accepted");
        value(CalibrationSerializer::save(path,original));check(bytes(path)==preserved,"replacement differs");
    }
    write(bad,"not yaml: [broken");check(std::holds_alternative<OperationError>(CalibrationSerializer::load(bad)),"corrupt file accepted");
    check(std::holds_alternative<OperationError>(CalibrationSerializer::load(dir.path()+"/absent.yml")),"missing file accepted");
    for(int i=1;i<argc;++i)value(CalibrationSerializer::load(app.arguments()[i]));
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}std::cout<<"Parameter serialization and CSV checks passed\n";}
