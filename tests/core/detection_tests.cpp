#include "CalibrationContracts.hpp"
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>

void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
    try {
        auto engine = camcalib::makeCalibrationEngine();
        camcalib::CalibrationConfig config;
        // Generate a 10x7 board with 9x6 inner corners in memory so the test needs no downloaded photographs.
        cv::Mat board(360,480,CV_8UC1,cv::Scalar(255));
        for (int r=0;r<7;++r) for(int c=0;c<10;++c)
            if ((r+c)%2==0) cv::rectangle(board, {40+c*40,40+r*40,40,40}, cv::Scalar(0), cv::FILLED);
        const auto original=board.clone();
        for (auto model : {camcalib::LensModel::Pinhole,camcalib::LensModel::Fisheye}) for(bool high : {false,true}) {
            config.highDistortion=high;
            config.model=model;
            for (bool color : {false,true}) {
                cv::Mat image;
                if(color) cv::cvtColor(board,image,cv::COLOR_GRAY2BGR); else image=board;
                auto result=engine->detect("fixture",image,config);
                require(std::holds_alternative<camcalib::DetectionResult>(result),"synthetic board failed");
                const auto& d=std::get<camcalib::DetectionResult>(result);
                require(d.imageId=="fixture" && d.imageSize==board.size() && d.corners.size()==54,"metadata/count");
                // Symmetric boards allow valid corner orders rotated by 180 degrees; do not force pixel x/y sorting.
                for(std::size_t i=0;i<d.corners.size();++i) {
                    const auto p=d.corners[i];
                    const cv::Point2f forward(79.5f+40*(i%9),79.5f+40*(i/9));
                    const std::size_t j=53-i;
                    const cv::Point2f reverse(79.5f+40*(j%9),79.5f+40*(j/9));
                    const bool reversed=d.corners.front().x>300;
                    require(cv::norm(p-(reversed?reverse:forward))<0.2,"coordinate/order mismatch");
                }
            }
        }
        for(auto type : {camcalib::PatternType::AsymmetricCircles,camcalib::PatternType::SymmetricCircles}) {
            camcalib::CalibrationConfig circlesConfig;circlesConfig.pattern=type;
            if(type==camcalib::PatternType::AsymmetricCircles){circlesConfig.innerCols=4;circlesConfig.innerRows=11;}
            cv::Mat circles(660,600,CV_8UC1,cv::Scalar(255));
            for(int r=0;r<circlesConfig.innerRows;++r)for(int c=0;c<circlesConfig.innerCols;++c) {
                int x=type==camcalib::PatternType::AsymmetricCircles?(2*c+r%2)*24:c*48;
                cv::circle(circles,{50+x,60+r*48},8,cv::Scalar(0),-1,cv::LINE_AA);
            }
            auto result=engine->detect("circles",circles,circlesConfig);
            require(std::holds_alternative<camcalib::DetectionResult>(result),"circle pattern detection");
            require(std::get<camcalib::DetectionResult>(result).corners.size()==size_t(circlesConfig.innerRows*circlesConfig.innerCols),"circle count");
        }
        require(cv::norm(board,original,cv::NORM_INF)==0,"input modified");
        // Use an ROI with a row stride larger than its width to verify non-contiguous image handling.
        cv::Mat padded(400,520,CV_8UC1,cv::Scalar(255));
        board.copyTo(padded(cv::Rect(20,20,480,360)));
        require(std::holds_alternative<camcalib::DetectionResult>(engine->detect("roi",padded(cv::Rect(20,20,480,360)),config)),"noncontiguous ROI");
        // Failures must return an error code, description and image ID rather than only an empty point set.
        auto fail=[&](const cv::Mat& image, camcalib::ErrorCode code) {
            const auto result=engine->detect("bad",image,config);
            require(std::holds_alternative<camcalib::OperationError>(result),"expected error");
            const auto& e=std::get<camcalib::OperationError>(result);
            require(e.code==code && e.imageId==std::optional<std::string>("bad") && !e.message.empty(),"error metadata");
        };
        fail({},camcalib::ErrorCode::InvalidImage);
        fail(cv::Mat(50,50,CV_16UC1),camcalib::ErrorCode::InvalidImage);
        fail(cv::Mat(50,50,CV_8UC4),camcalib::ErrorCode::InvalidImage);
        fail(cv::Mat(360,480,CV_8UC1,cv::Scalar(255)),camcalib::ErrorCode::CornersNotFound);
        auto occluded=board.clone(); occluded(cv::Rect(150,40,180,280)).setTo(255);
        fail(occluded,camcalib::ErrorCode::CornersNotFound);
        config.innerCols=2; fail(board,camcalib::ErrorCode::InvalidConfig);
        config.innerCols=0; fail(board,camcalib::ErrorCode::InvalidConfig);
        config.innerCols=std::numeric_limits<int>::max(); fail(board,camcalib::ErrorCode::InvalidConfig);
        config.innerCols=9;config.innerRows=-1; fail(board,camcalib::ErrorCode::InvalidConfig);
        config.innerRows=6;config.model=static_cast<camcalib::LensModel>(99);fail(board,camcalib::ErrorCode::InvalidConfig);
        config.model=camcalib::LensModel::Pinhole;
        require(std::holds_alternative<camcalib::OperationError>(engine->detect("",board,config)),"empty id accepted");
        // Detection does not use physical spacing or solver settings and must work before dimensions are confirmed.
        config.squareSize=std::numeric_limits<double>::quiet_NaN();config.solver.maxIterations=0;
        require(std::holds_alternative<camcalib::DetectionResult>(engine->detect("unknown-size",board,config)),"solver-only validation leaked into detection");
        std::cout<<"PASS: BGR/gray, both models, coordinates/order, ROI, input immutability, invalid inputs and missing/occluded board\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
