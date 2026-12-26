#include "CalibrationContracts.hpp"

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

camcalib::CalibrationSolution fixture(camcalib::LensModel model)
{
    camcalib::CalibrationSolution solution;
    solution.config.model = model;
    solution.imageSize = {640, 480};
    solution.K = {400.0, 0.0, 320.0, 0.0, 410.0, 240.0, 0.0, 0.0, 1.0};
    solution.D = model == camcalib::LensModel::Pinhole
        ? std::vector<double>{-0.2, 0.03, 0.001, -0.002, -0.005}
        : std::vector<double>{-0.04, 0.008, -0.002, 0.0003};
    return solution;
}

camcalib::UndistortResult run(const camcalib::ICalibrationEngine& engine,
                             const cv::Mat& image, const camcalib::CalibrationSolution& solution,
                             double fieldOfView)
{
    auto answer = engine.undistort(image, solution, {fieldOfView});
    if (auto* error = std::get_if<camcalib::OperationError>(&answer))
    {
        throw std::runtime_error(error->message + ": " + error->detail);
    }
    return std::get<camcalib::UndistortResult>(answer);
}

void testGeometry(const camcalib::ICalibrationEngine& engine, camcalib::LensModel model)
{
    const auto solution = fixture(model);
    // Verify row strides with a non-contiguous ROI; gradients expose sampling positions without temporary images.
    cv::Mat backing(500, 680, CV_8UC3, cv::Scalar::all(255));
    cv::Mat image = backing(cv::Rect(20, 10, 640, 480));
    for (int y = 0; y < image.rows; ++y)
    {
        for (int x = 0; x < image.cols; ++x)
        {
            image.at<cv::Vec3b>(y, x) = {static_cast<unsigned char>(x / 4),
                                         static_cast<unsigned char>(y / 3), 100};
        }
    }
    const auto before = image.clone();

    for (double fieldOfView : {0.0, 0.5, 1.0})
    {
        auto output = run(engine, image, solution, fieldOfView);
        require(output.image.size() == image.size() && output.image.type() == image.type(), "output size/type");
        require(output.image.data != image.data, "output aliases input");
        require(cv::norm(image, before, cv::NORM_INF) == 0.0, "input image modified");
        require(output.newK(0, 0) > 0.0 && output.newK(1, 1) > 0.0, "invalid new K");

        // Independently map output pixels through normalized rays and the original projection model to verify mapping direction.
        int checked = 0;
        for (int y = 40; y < 480; y += 50)
        {
            for (int x = 40; x < 640; x += 50)
            {
                const auto ray = output.newK.inv() * cv::Vec3d(x, y, 1.0);
                const std::vector<cv::Point3d> point{{ray[0], ray[1], ray[2]}};
                const cv::Mat distortion(solution.D, true);
                std::vector<cv::Point2d> projected;
                if (model == camcalib::LensModel::Pinhole)
                {
                    cv::projectPoints(point, cv::Vec3d(0, 0, 0), cv::Vec3d(0, 0, 0),
                                      solution.K, distortion, projected);
                }
                else
                {
                    cv::fisheye::projectPoints(point, projected, cv::Vec3d(0, 0, 0),
                                              cv::Vec3d(0, 0, 0), solution.K, distortion);
                }

                const auto source = projected.front();
                const auto actual = output.image.at<cv::Vec3b>(y, x);
                if (source.x >= 1.0 && source.x < 638.0 && source.y >= 1.0 && source.y < 478.0)
                {
                    // Allow less than one intensity level of error from integer gradient rounding and bilinear interpolation.
                    require(std::abs(actual[0] - source.x / 4.0) < 1.5, "horizontal geometry");
                    require(std::abs(actual[1] - source.y / 3.0) < 1.5, "vertical geometry");
                    require(actual[2] == 100, "interior constant channel");
                    ++checked;
                }
                else if (source.x < -1.0 || source.x > 640.0 || source.y < -1.0 || source.y > 480.0)
                {
                    require(actual == cv::Vec3b(0, 0, 0), "out-of-bounds pixels not black");
                }
            }
        }
        require(checked > 20, "insufficient interior samples");

        cv::Mat gray;
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
        auto grayOutput = run(engine, gray, solution, fieldOfView);
        require(grayOutput.image.type() == CV_8UC1 && grayOutput.image.size() == gray.size(), "grayscale support");
        output.image.setTo(0);
        require(cv::norm(image, before, cv::NORM_INF) == 0.0, "mutable output affects input");
    }

    auto narrow = run(engine, image, solution, 0.0);
    if(model==camcalib::LensModel::Fisheye)
        require(narrow.newK(0,0)>=solution.K(0,0) && narrow.newK(1,1)>=solution.K(1,1),"default fisheye preview must not widen beyond fitted focal length");
    auto wide = run(engine, image, solution, 1.0);
    require(wide.newK(0, 0) <= narrow.newK(0, 0) + 1e-8, "field-of-view option ignored");
    require(cv::norm(cv::Mat(wide.newK), cv::Mat(narrow.newK)) > 0.1, "field-of-view has no effect");

    // Zero D removes additional model distortion; fisheye projection still differs from pinhole projection.
    auto zeroDistortion = solution;
    std::fill(zeroDistortion.D.begin(), zeroDistortion.D.end(), 0.0);
    require(!run(engine, image, zeroDistortion, 0.0).image.empty(), "zero distortion rejected");
}

void testScale(const camcalib::ICalibrationEngine& engine)
{
    const cv::Mat image(480,640,CV_8UC3,cv::Scalar::all(100));
    const auto fish=fixture(camcalib::LensModel::Fisheye);
    const auto base=std::get<camcalib::UndistortResult>(engine.undistort(image,fish,{0.0,1.0}));
    for(double scale : {0.5,2.0}) {
        const auto answer=engine.undistort(image,fish,{0.0,scale});
        require(std::holds_alternative<camcalib::UndistortResult>(answer),"scale failed");
        const auto& out=std::get<camcalib::UndistortResult>(answer);
        require(std::abs(out.newK(0,0)-base.newK(0,0)*scale)<1e-8 &&
            std::abs(out.newK(1,1)-base.newK(1,1)*scale)<1e-8,"scale did not change output focal length");
        require(out.newK(0,2)==base.newK(0,2) && out.newK(1,2)==base.newK(1,2),"scale shifted principal point");
    }
    for(double scale : {0.0,-1.0,std::numeric_limits<double>::quiet_NaN()})
        require(std::holds_alternative<camcalib::OperationError>(engine.undistort(image,fish,{0.0,scale})),"invalid scale accepted");
    const auto pin=fixture(camcalib::LensModel::Pinhole);
    const auto a=std::get<camcalib::UndistortResult>(engine.undistort(image,pin,{0.0,1.0}));
    const auto b=std::get<camcalib::UndistortResult>(engine.undistort(image,pin,{0.0,2.0}));
    require(a.newK==b.newK,"fisheye scale affected pinhole model");
}

void testFisheyeEdgeFailure(const camcalib::ICalibrationEngine& engine)
{
    auto fish = fixture(camcalib::LensModel::Fisheye);
    // theta - 0.5 theta^3 peaks below every edge midpoint's normalized radius.
    fish.D = {-0.5, 0.0, 0.0, 0.0};
    cv::Mat image(fish.imageSize, CV_8UC1, cv::Scalar(0));
    image.at<uchar>(240,320) = 255;
    auto preview = run(engine, image, fish, 0.0);
    require(preview.newK == fish.K && preview.image.at<uchar>(240,320) == 255,
            "failed edge inversion must preserve the central projection");
}

void testInvalidInput(const camcalib::ICalibrationEngine& engine)
{
    using camcalib::ErrorCode;
    const auto solution = fixture(camcalib::LensModel::Pinhole);
    const cv::Mat image(480, 640, CV_8UC3, cv::Scalar::all(100));
    auto expect = [&](const cv::Mat& input, const camcalib::CalibrationSolution& result,
                      double fieldOfView, ErrorCode code)
    {
        auto answer = engine.undistort(input, result, {fieldOfView});
        require(std::holds_alternative<camcalib::OperationError>(answer), "invalid input accepted");
        const auto& error = std::get<camcalib::OperationError>(answer);
        require(error.code == code && !error.message.empty(), "incorrect error");
    };

    expect({}, solution, 0.0, ErrorCode::InvalidImage);
    expect(cv::Mat(480, 640, CV_16UC1), solution, 0.0, ErrorCode::InvalidImage);
    expect(cv::Mat(480, 640, CV_8UC4), solution, 0.0, ErrorCode::InvalidImage);
    expect(cv::Mat(1, 32767, CV_8UC1), solution, 0.0, ErrorCode::InvalidImage);
    expect(cv::Mat(240, 320, CV_8UC3), solution, 0.0, ErrorCode::ImageSizeMismatch);
    for (double fieldOfView : {-0.1, 1.1, std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity()})
    {
        expect(image, solution, fieldOfView, ErrorCode::InvalidConfig);
    }
    auto invalid = solution;
    invalid.imageSize = {};
    expect(image, invalid, 0.0, ErrorCode::InvalidResult);
    invalid = solution;
    invalid.config.model = static_cast<camcalib::LensModel>(99);
    expect(image, invalid, 0.0, ErrorCode::InvalidResult);
    for (auto model : {camcalib::LensModel::Pinhole, camcalib::LensModel::Fisheye})
    {
        invalid = fixture(model);
        invalid.D.pop_back();
        expect(image, invalid, 0.0, ErrorCode::InvalidResult);
        invalid = fixture(model);
        invalid.D[0] = std::numeric_limits<double>::infinity();
        expect(image, invalid, 0.0, ErrorCode::InvalidResult);
    }
    for (double focal : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()})
    {
        invalid = solution;
        invalid.K(0, 0) = focal;
        expect(image, invalid, 0.0, ErrorCode::InvalidResult);
    }
    invalid = solution;
    invalid.K(2, 2) = 2.0;
    expect(image, invalid, 0.0, ErrorCode::InvalidResult);
    invalid = solution;
    invalid.K(0, 1) = 1.0;
    expect(image, invalid, 0.0, ErrorCode::InvalidResult);
}
} // namespace

int main()
{
    try
    {
        auto engine = camcalib::makeCalibrationEngine();
        testGeometry(*engine, camcalib::LensModel::Pinhole);
        testGeometry(*engine, camcalib::LensModel::Fisheye);
        testInvalidInput(*engine);
        testScale(*engine);
        testFisheyeEdgeFailure(*engine);
        std::cout << "PASS: both models, sampling geometry, field of view, grayscale/BGR/ROI, ownership, invalid inputs\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
